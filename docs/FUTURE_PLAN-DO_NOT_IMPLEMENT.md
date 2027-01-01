# FUTURE_PLAN — Roadmap de Producción, Plataformas y Gráficos Avanzados (NO IMPLEMENTAR)

> **ADVERTENCIA PARA AGENTES IA (`@architect`, `@architect_deep`, `@cpp_dev`, `@qa_agent`):**
> **NO implementar ninguna tarea ni preparar código especulativo de este documento.**
> Este archivo es exclusivamente un *backlog* de referencia para futuras versiones de **EngineV4** una vez completadas las Fases 0–8 de `PLAN.md`. Ignorar por completo durante la ejecución del plan activo salvo instrucción explícita del usuario.

> **Etiquetas de enrutado y verificación:**
> - `[direct]`: Sin arquitecto; implementación directa con `@cpp_dev` y verificación con `@qa_agent`.
> - `[arch: std]`: Diseño previo de headers `.h` con `@architect` (modelo estándar).
> - `[arch: deep]`: Diseño previo de headers `.h` con `@architect_deep` (modelo superior, 1 solo turno).
> - `[asan]`: Ejecutar `cmake --build --preset debug-asan --target <Target>` y `ctest --preset debug-asan -R "<Patron>"` (o la suite completa en cierres de fase) además del preset `debug`.
>
> **Targets del motor:** PC, consolas, Meta Quest (XR), Android e iOS.

---

## Fase 9: Workflow de Iteración, Caché de PSOs y Telemetría de Producción

*Base de productividad, eliminación de stutter y observabilidad real en builds `shipping` (especialmente crítico para clavar 72/90/120 Hz en Meta Quest y evitar OOM en iOS/consolas) antes de escalar gameplay y gráficos.*

- [ ] **F9-01 — Hot-Reload Completo de Shaders, Materiales y Texturas**:
  - [ ] **F9-01a** `[arch: std]` `[asan]`: Implementar `CFileWatcher` multiplataforma (solo en builds de Editor, excluido en `shipping` de `F8-03b`) vigilando marcas de tiempo en directorios de assets de motor y juego para recargar `.mat`, texturas y recompilar shaders GLSL/MSL en caliente sin invalidar `Handle<T>` (`F0-02`) y con *rollback* seguro ante errores de sintaxis (nota: `.psy` ya dispone de Hot-Reload desde `F6-01c`). *DoD:* Test headless modificando un `.mat` y un shader inválido/válido verificando *rollback* sin crash y actualización del recurso manteniendo handles válidos.

- [ ] **F9-02 — Caché Persistente de PSOs en RHI (`VkPipelineCache` / `MTLBinaryArchive`)**:
  - [ ] **F9-02a** `[arch: std]` `[asan]`: Implementar persistencia en disco de cachés de *pipelines* a nivel de RHI (`VkPipelineCache` en Vulkan para PC/Android/Quest y `MTLBinaryArchive` en Metal para iOS/macOS) guardadas en la ruta de caché por plataforma, con validación de versión de driver/GPU y carga asíncrona en arranque junto a precalentado de variantes base. *DoD:* Arranque en frío vs arranque en caliente en Vulkan y Metal demostrando reducción medible del tiempo de creación de PSOs y 0 tirones al mostrar materiales/efectos por primera vez.

- [ ] **F9-03 — Profiling en Release (Tracy + GPU Timestamps), Presupuestos de Memoria y Crash Logs**:
  - [ ] **F9-03a** `[arch: std]` `[asan]`: Integrar instrumentación de bajo overhead opcional por CMake (`ENGINE_ENABLE_PROFILER`, compilable incluso en `Release`/`Profile` sin Dear ImGui) basada en Tracy para CPU/workers de `CJobSystem` (`F5-00`) y consultas de *GPU Timestamps* en `CRenderGraph` (Vulkan + Metal). *DoD:* Captura de frame completa en build optimizada mostrando tiempos por pase de GPU y por worker de CPU con overhead despreciable.
  - [ ] **F9-03b** `[arch: std]` `[asan]`: Implementar seguimiento de memoria por categoría/etiqueta (`AllocTag`: Render, Textures, Meshes, Physics, Audio, Particles, UI, Gameplay) para RAM y VRAM con alertas de presupuesto por plataforma (iOS/Quest/consolas), junto a un *sink* ligero de logs rotativos y volcado básico de crash/stacktrace a archivo en la carpeta de datos de usuario. *DoD:* Test headless verificando contabilidad exacta de asignaciones/liberaciones por `AllocTag` (0 derivas al destruir escenas) y generación limpia de archivo de log bajo ASan.

---

## Fase 10: Núcleo de Gameplay Avanzado (Física, Animación, Guardado y Localización)

*Cierra los cuatro pilares funcionales imprescindibles para desarrollar y publicar juegos completos sobre la base de Fases 0–8.*

- [ ] **F10-01 — Física de Gameplay: Colliders de Malla Estática, Triggers y Eventos**:
  - [ ] **F10-01a** `[arch: deep]` `[asan]`: Implementar `StaticMeshCollider` basado en un BVH estático de triángulos contiguo para colisión contra escenarios complejos (primitivas, cápsulas y cascos convexos de `F4-02`/`F4-03`, además de raycasts/sweeps de `F4-05`), incluyendo pre-horneado del BVH en binario (`.colb` o chunk en `.meshb`) vía `CAssetCodecRegistry` (`F8-01a`) y `engine_cooker` (`F8-02a`) para evitar construcción en runtime en móvil/Quest. *DoD:* Test headless lanzando 1000 raycasts, sweeps de cápsula y cuerpos rígidos sobre una malla de nivel de >50k triángulos con paridad exacta tras *round-trip* binario y 0 fugas bajo ASan.
  - [ ] **F10-01b** `[arch: std]` `[asan]`: Añadir modo **Trigger/Sensor** (sin resolución de impulsos) en `CPhysicsWorld` (`F4-04`) y sistema de eventos de colisión/solapamiento persistentes (`OnCollisionEnter`, `OnCollisionStay`, `OnCollisionExit` y equivalentes `OnTrigger*`) despachados vía `EventQueue` (`F0-02`) de forma segura para ECS. *DoD:* Test headless verificando la secuencia exacta `Enter -> Stay -> Exit` tanto en colisiones sólidas como en volúmenes trigger y limpieza al destruir una de las entidades dentro del trigger.

- [ ] **F10-02 — Animación en Runtime: Blending, State Machine, Notifies y Root Motion**:
  - [ ] **F10-02a** `[arch: deep]` `[asan]`: Implementar capa de evaluación de animación sobre `SkeletonAsset`/`AnimationClip` (`F5-01`) y skinning GPU (`F5-02`) con *crossfading* suave, *Blend Trees* 1D y 2D (interpolación de poses en espacio local con *slerp*/nlerp SIMD), máscaras de huesos por capas (ej. torso superior independiente de piernas) y extracción opcional de **Root Motion** (delta de traslación/rotación por frame para el controlador de personaje). *DoD:* Test headless evaluando en paralelo (`CJobSystem`) 200 esqueletos con blend trees y capas enmascaradas sin NaNs, sin asignaciones por frame y con *root motion* determinista.
  - [ ] **F10-02b** `[arch: std]` `[asan]`: Implementar `CAnimStateMachine` declarativa (estados, transiciones por parámetros, tiempos de mezcla) y **Animation Events/Notifies** (disparo exacto de eventos por tiempo normalizado/frame para SFX, partículas `.psy` o lógica de combate), junto a su esquema JSON fuente, codec binario (`.animgraphb`) en `engine_cooker` (`F8-02a`) e integración en `CPrefabAsset` (`F7-03a`). *DoD:* Test headless recorriendo transiciones con eventos en bordes de bucle (*wrap-around*) verificando disparo único y exacto de cada *notify* y *round-trip* binario.

- [ ] **F10-03 — Sistema de Guardado Robusto (`CSaveSystem`)**:
  - [ ] **F10-03a** `[arch: std]` `[asan]`: Implementar `CSaveSystem` para gestión de *slots* de partida versionados (vinculado al campo de versión de guardado de `game.json` en `F7-05a`) sobre `CBinaryWriter`/`CBinaryReader` (`F8-01a`) con `XXHash64`, migración de esquemas, **escritura atómica** (archivo temporal + *fsync* + *rename* + copia `.bak` de recuperación automática ante corrupción) y cola **asíncrona** fuera del hilo de render/gameplay (requisito estricto en consolas y móvil). *DoD:* Test headless verificando escrituras/lecturas asíncronas, recuperación automática desde `.bak` tras corromper el archivo principal y migración limpia de un slot v1 a v2 bajo ASan.

- [ ] **F10-04 — Localización (`i18n` / String Tables)**:
  - [ ] **F10-04a** `[arch: std]` `[asan]`: Implementar `CLocalizationSystem` basado en tablas de cadenas UTF-8 indexadas por hash/clave (formato fuente JSON/CSV `.loc` y binario `.locb` cocinado en `engine_cooker` `F8-02a` para `.pak`), con soporte de formato con argumentos posicionales (`{0}`, `{1}`), *fallback* seguro a idioma por defecto, cambio de idioma en caliente sincronizado con la UI In-Game (`F7-04`) y persistencia de idioma en `user_settings.json` (`F7-01b`). *DoD:* Test headless verificando carga desde `.locb`, cambio de idioma en caliente sin fugas, sustitución de argumentos y *fallback* ante claves faltantes.

---

## Fase 11: Capa Nativa Multiplataforma, Servicios de Plataforma y Runtime XR (Meta Quest)

*Consolida el despliegue nativo en Android, iOS, Meta Quest y la preparación para consolas. Se implementa antes de los pases visuales pesados (Fases 13–15) para que todo el `CRenderGraph` nazca compatible con renderizado estereoscópico Multiview.*

- [ ] **F11-01 — Bootstrap Nativo Móvil y Contratos RHI para Consolas**:
  - [ ] **F11-01a** `[arch: std]`: Implementar el *glue* nativo de ciclo de vida y superficie para Android (`android_native_app_glue` + `ANativeWindow` + Vulkan) e iOS (`UIApplication`/`CAMetalLayer` + Metal), enlazando directamente todos los eventos del SO a `IGameApp` (`OnSuspend`, `OnResume`, `OnSurfaceLost`, `OnSurfaceRecreated` de `F7-05a`), gestión de *Safe Area insets* para `F7-04a` y *audio session* para `F7-02a`. *DoD:* `template_game` empaquetado con `.pak` (`F8-03`) arrancando, pasando a segundo plano y reanudando limpiamente sin crashes ni pérdida de superficie en Android e iOS.
  - [ ] **F11-01b** `[arch: std]`: Auditar y aislar los puntos de extensión del RHI y plataforma (memoria de GPU, *swapchain*, *shader bytecode* y *platform storage*) para garantizar que añadir futuros backends propietarios (DX12 para Xbox o APIs de Sony/Nintendo bajo NDA) no requiera tocar `CRenderGraph`, ECS ni los proyectos de `games/`. *DoD:* Backend *null/mock* compilando como tercer backend RHI de validación en CI sin condicionales `#ifdef` específicos de API fuera de `rhi/`.

- [ ] **F11-02 — `IPlatformServices`, Háptica y Certificación de Consolas**:
  - [ ] **F11-02a** `[arch: std]` `[asan]`: Definir `IPlatformServices` con implementación base (PC/Móvil/Quest y stubs extensibles para SDKs de consola/Steam/Play Games/Game Center) cubriendo: **háptica unificada** (rumble de gamepad, impulsos hápticos de mandos Quest, Taptic Engine en iOS), detección obligatoria de **desconexión de mando activo** (disparando pausa automática y aviso en UI), usuario activo, logros/trofeos y gancho opcional de sincronización de *cloud saves* conectado a `CSaveSystem` (`F10-03a`). *DoD:* Test headless simulando desconexión/reconexión de mando, disparo de perfiles hápticos y sincronización simulada de *cloud save* sin bloqueos ni fugas.

- [ ] **F11-03 — Runtime XR (OpenXR), Multiview y Foveated Rendering (Meta Quest / PCVR)**:
  - [ ] **F11-03a** `[arch: deep]` `[asan]`: Integrar **OpenXR** como proveedor nativo de sesión, *frame pacing* (`xrWaitFrame`/`xrBeginFrame`/`xrEndFrame`), *swapchain* estéreo y *tracking* 6DoF (HMD + mandos Touch/manos) conectado directamente a los proveedores 6DoF de `CInputSystem` (`F7-01a`), a la interacción raycast 3D de UI *World-Space* (`F7-04b`) y a la háptica de `F11-02a`. *DoD:* Escena de validación corriendo con seguimiento de cabeza y mandos 6DoF en simulador OpenXR/Meta Quest con *frame pacing* estable y 0 fugas bajo ASan.
  - [ ] **F11-03b** `[arch: deep]`: Extender `CRenderGraph` y el backend Vulkan con **`VK_KHR_multiview`** (renderizado de ambos ojos en un único *draw pass* con `Texture2DArray` de 2 capas y `gl_ViewIndex` en shaders GLSL), *Frustum Culling* por frustum envolvente estéreo y soporte de ***Fixed/Dynamic Foveated Rendering* (FFR)** mediante *Fragment Density Map* (`VK_EXT_fragment_density_map`) en Meta Quest. *DoD:* Escena PBR + partículas `.psy` + UI *World-Space* renderizando en estéreo *single-pass* Multiview con FFR activable en Meta Quest, reduciendo los *draw calls* de CPU a la mitad frente a doble pase tradicional.

---

## Fase 12: Configuración Gráfica Extrema, Presets Multiplataforma y Optimización de Geometría

*Sistema centralizado de escalabilidad que gobierna todas las plataformas (`Mobile_Potato`, `Mobile_Low`, `Mobile_High`, `Quest_XR`, `Console_Performance`, `Console_Quality`, `PC_Low`, `PC_Medium`, `PC_High`, `PC_Ultra`, `Custom`), junto a LODs e instancing automático para sostener el framerate objetivo antes de sumar efectos pesados.*

- [ ] **F12-01 — Arquitectura de `SGraphicsSettings`, Presets y Persistencia**:
  - [ ] **F12-01a** `[arch: deep]` `[asan]`: Definir `SGraphicsSettings` (struct plano y versionado) cubriendo todas las categorías del motor (los campos de fases posteriores llevan *capability flags* y valor seguro por defecto hasta activarse):
    - **Pantalla, XR y Frame Pacing:** modo de ventana (`Windowed`, `Borderless`, `Fullscreen`), resolución de salida, `fRenderScale` (`0.35`–`2.0` *supersampling*), `ePresentMode` (`Immediate`, `VSync`, `Mailbox`), `uMaxFps` (`30`/`60`/`72`/`90`/`120`/`144`/`0` ilimitado), `uFramesInFlight` (`2`/`3`) y nivel de **Foveated Rendering XR** (`Off`/`Low`/`Medium`/`High` de `F11-03b`).
    - **Sombras:** activación global, resolución del *Shadow Map* (`512`/`1024`/`2048`/`4096`), número de cascadas CSM (`1`–`4`, Fase 14), distancia máxima de sombras, modo de filtrado (`Hard`, `PCF 3x3`, `PCF 5x5`), *normal/depth bias*, resolución del atlas de sombras locales (Fase 13) y sombras en partículas/props.
    - **Iluminación PBR, IBL y Decals:** calidad de IBL (`Off`, `DiffuseOnly`, `Full`, Fase 13), intensidad ambiental, límite máximo de luces puntuales/spot activas (`8`/`16`/`32`/`64`/Clustered), distancia de *culling* de luces y presupuesto máximo de *Decals* activos (Fase 13).
    - **Oclusión Ambiental (SSAO/GTAO — Fase 14):** modo (`Off`, `SSAO`, `GTAO`), resolución (`Half`, `Full`), muestras por píxel (`4`/`8`/`16`/`32`), radio, intensidad y calidad de *bilateral blur*.
    - **Post-Procesado (Fase 13):** pipeline HDR (`RGBA16F` vs SDR rápido), *Tone Mapper* (`None`, `Reinhard`, `ACES`, `AgX`), exposición/gamma, *Bloom* (`Off`/`Low`/`High`, umbral, intensidad, nº de mips), Antialiasing (`Off`, `FXAA`, `SMAA`, `MSAA 2x/4x`), niebla de distancia/altura y *vignette*/*sharpening*.
    - **Texturas y Geometría:** nivel de *Mip Bias* (`Full`/`Half`/`Quarter`), filtrado anisotrópico (`1x`/`2x`/`4x`/`8x`/`16x`), sesgo de distancia de *Frustum Culling*/**LODs** (`F12-02`) y calidad de *skinning* (evaluación completa vs reducida a distancia).
    - **Partículas (`PSY`):** escala global de presupuesto (`0.25`–`2.0`), límite máximo de partículas activas, *Soft Particles* (`On`/`Off`), calidad de *sorting* de transparencias, *Particle Cutouts* (`On`/`Off`), *Lit Particles* (`On`/`Off`) y resolución de *ribbons*.
    - **Físicas y Telemetría (avanzado):** substeps máximos de `CPhysicsWorld`, límite de escombros activos (Fase 18) y *overlay* de FPS/frame-time.
    - Implementar serialización JSON con *clamping* seguro, perfiles de solo lectura (`assets/config/graphics_presets.json`, empaquetables en `.pak`), enlace con el preset por defecto de `game.json` (`F7-05a`), detección automática de perfil inicial por plataforma y guardado de *overrides* en la sección `"graphics"` de `user_settings.json` (`F7-01b`). *DoD:* Test headless de *round-trip* de todos los campos, *clamping* ante valores corruptos y fusión `Preset + UserOverrides`.
  - [ ] **F12-01b** `[arch: std]` `[asan]`: Implementar `CGraphicsConfigSystem` con *dirty flags* granulares por subsistema (`SwapchainDirty`, `ViewportDirty`, `ShadowsDirty`, `RenderGraphDirty`, `ParticlesDirty`, `TexturesDirty`, `XrDirty`) para que cambiar cualquier opción en caliente solo recree los recursos estrictamente afectados sin reiniciar la app ni provocar fugas en recursos diferidos. *DoD:* Test headless simulando cambios masivos entre todos los presets y *toggles* individuales verificando reconstrucción selectiva y 0 fugas bajo ASan.
  - [ ] **F12-01c** `[direct]`: Exponer el selector completo de configuración gráfica tanto en un panel de Dear ImGui (Editor) como en el menú de opciones In-Game (`F7-04`), con pestañas por categoría, modo *Básico* (selector de preset) y modo *Extremo/Avanzado* (todos los controles disponibles), botón *Aplicar/Revertir* con temporizador de seguridad para resolución y vista previa en vivo del impacto en FPS/memoria. *DoD:* Cambio en vivo de presets y parámetros individuales en Vulkan y Metal sin crashes ni artefactos de *swapchain*.

- [ ] **F12-02 — Cadenas de LODs en `MeshAsset` y Hardware Instancing Automático**:
  - [ ] **F12-02a** `[arch: std]` `[asan]`: Extender `MeshAsset` (incrementando `SchemaVersion` en `.meshb` de `F8-01b`) para almacenar múltiples niveles de detalle (`LOD0`–`LOD3` con umbrales de tamaño en pantalla), integrando generación automática de LODs (ej. `meshoptimizer`) y optimización de caché de vértices dentro de `engine_cooker` (`F8-02a`), con selección paralela en el pase de *Frustum Culling* (`F5-03a`) modulada por `SGraphicsSettings`. *DoD:* Test headless verificando selección determinista de LOD por distancia/escala y paridad de *round-trip* en `.meshb`.
  - [ ] **F12-02b** `[direct]`: Implementar agrupación automática por `(MeshHandle, LOD, MaterialHandle)` y renderizado por **Hardware Instancing** desde SSBO en el pase PBR (`F3-01`) y `ShadowPass` (`F3-03`) para geometría estática repetida (props, vegetación, arquitectura), compatible con Multiview (`F11-03b`). *DoD:* Escena de estrés con 5000 props estáticos repetidos demostrando reducción drástica de *draw calls* y frame-time en Vulkan y Metal.

---

## Fase 13: Calidad Visual Core — HDR, IBL, Post-Procesado, Luces Locales y Decals

*El mayor salto visual sobre el pase PBR (`F3-01`) y las partículas HDR (`F6-01c`). Todos los pases respetan `SGraphicsSettings` (`F12-01`) y `VK_KHR_multiview` (`F11-03b`).*

- [ ] **F13-01 — Pipeline HDR (`RGBA16F`) y Post-Procesado en `CRenderGraph`**:
  - [ ] **F13-01a** `[arch: deep]`: Migrar el color attachment principal de `CViewport` a `RGBA16F` (con fallback opcional a SDR según `SGraphicsSettings`) e implementar el pase final de Post-Procesado (GLSL + MSL, compatible con Multiview) con *Tone Mapping* seleccionable (`ACES`, `AgX`, `Reinhard`), control de exposición y conversión lineal $\to$ sRGB. *DoD:* Escena con luces y partículas HDR renderizando sin *clipping* duro en Vulkan y Metal.
  - [ ] **F13-01b** `[direct]`: Implementar *Bloom* físico en `CRenderGraph` (cadena de *downsample*/*upsample* en mipmaps con filtro de Karis para evitar *fireflies*), *Fog* exponencial/altura y pase opcional de Antialiasing en espacio de pantalla (`FXAA`/`SMAA`) o MSAA para XR/móvil. *DoD:* Todos los pases se activan y omiten limpiamente según `SGraphicsSettings` sin asignar *render targets* cuando están desactivados.

- [ ] **F13-02 — Image-Based Lighting (IBL), Skybox y Cooking de Entornos**:
  - [ ] **F13-02a** `[arch: deep]` `[asan]`: Implementar carga/generación de *Environment Cubemap* (`.hdr`/`.ktx`), *Irradiance Map* (difuso ambiental), *Prefiltered Environment Map* (especular por rugosidad) y *BRDF Integration LUT*, registrados directamente en la tabla Bindless global y con soporte de pre-horneado/empaquetado en `engine_cooker` (`F8-02`) para builds `shipping`. *DoD:* Test headless validando generación/carga de LUTs y cubemaps, cocinado a binario y ciclo de vida Bindless bajo ASan.
  - [ ] **F13-02b** `[direct]`: Integrar muestreo IBL en los shaders PBR (GLSL + MSL) y añadir pase de *Skybox* con Reverse-Z (`z = 0.0`, compatible con Multiview). *DoD:* Materiales metálicos y dieléctricos reflejan correctamente el entorno en Vulkan y Metal respetando el nivel de calidad IBL de `SGraphicsSettings`.

- [ ] **F13-03 — Luces Spot, Atlas de Sombras Locales y Pase General de Decals**:
  - [ ] **F13-03a** `[arch: std]`: Extender el sistema de luces (`F3-02`) con **Spot Lights** (cono interior/exterior y atenuación física) y un **Atlas de Sombras Locales** (sub-regiones dinámicas por prioridad/distancia configurables en `SGraphicsSettings`) muestreado en los shaders PBR (GLSL + MSL). *DoD:* Escena con linternas/focos proyectando sombras locales nítidas sin superar el presupuesto de atlas en Vulkan y Metal.
  - [ ] **F13-03b** `[arch: std]` `[asan]`: Implementar componente ECS `DecalComponent` y pase dedicado de **Decals proyectados** en `CRenderGraph` (reconstruyendo posición en mundo desde el *Depth Buffer* Reverse-Z para proyectar albedo/roughness/normal sobre geometría estática, con *pooling* y presupuesto máximo gobernado por `SGraphicsSettings`). *DoD:* Test headless de reciclaje de decals al superar el presupuesto y renderizado sin *z-fighting* ni distorsión en esquinas en Vulkan y Metal.

---

## Fase 14: Sombras Avanzadas (CSM) y Oclusión Ambiental (SSAO / GTAO)

*Mejora de profundidad espacial y calidad de sombreado en escenarios amplios, escalable para móvil, Quest, consolas y PC vía `SGraphicsSettings` (`F12-01`).*

- [ ] **F14-01 — Cascaded Shadow Maps (CSM)**:
  - [ ] **F14-01a** `[arch: deep]`: Evolucionar el pase de `ShadowPass` (`F3-03`) a un `Texture2DArray` de 1 a 4 cascadas (configurable vía `SGraphicsSettings`) con partición logarítmica-lineal del frustum y *texel snapping* para eliminar el *shadow shimmering* al mover la cámara. *DoD:* Test headless verificando matrices de cascadas, partición Reverse-Z y estabilidad de *texel snapping*.
  - [ ] **F14-01b** `[direct]`: Actualizar shaders PBR (GLSL + MSL) para selección de cascada, *blending* suave entre bordes de cascada y modo de filtrado seleccionable (`Hard`, `PCF 3x3`, `PCF 5x5`). *DoD:* Escenario extenso con sombras nítidas de cerca y estables a distancia en Vulkan y Metal.

- [ ] **F14-02 — Oclusión Ambiental en Espacio de Pantalla (SSAO / GTAO)**:
  - [ ] **F14-02a** `[arch: deep]`: Implementar pase de SSAO/GTAO en `CRenderGraph` (GLSL + MSL, compatible con Multiview y desactivable por preset en XR/móvil) leyendo el *Depth Buffer* Reverse-Z (`F0-03`) y normales reconstruidas o de *pre-pass*, con soporte de resolución completa o media (`Half-Res`) y pase de *bilateral blur* consciente de profundidad. *DoD:* Sombreado de contacto visible en esquinas y bases de objetos en Vulkan y Metal, con *toggle* limpio desde `SGraphicsSettings`.

---

## Fase 15: Compute Shaders, Clustered Forward+ y GPU-Driven Rendering

*Ampliación del RHI con Compute Pipelines e Indirect Drawing para escalar masivamente luces y draw calls (requisito previo de `F16-01b` y `F19-01`).*

- [ ] **F15-01 — Ampliación del RHI: Compute Pipelines y `DrawIndexedIndirect`**:
  - [ ] **F15-01a** `[arch: deep]` `[asan]`: Exponer `ComputePipeline`, `Dispatch` / `DispatchIndirect`, pases de cómputo en `CRenderGraph` (con barreras `COMPUTE <-> GRAPHICS`) y `DrawIndexedIndirect` en Vulkan y Metal. *DoD:* Test de integración ejecutando un Compute Shader que rellena un buffer indirecto consumido por un pase gráfico en ambos backends.

- [ ] **F15-02 — Clustered Forward+ (Miles de Luces Dinámicas)**:
  - [ ] **F15-02a** `[arch: deep]`: Implementar división del frustum en *clusters* 3D y *light culling* por *cluster* en *Compute Shader* (GLSL + MSL), integrándolo con el pase PBR (`F3-01`) para escalar más allá del límite de 64 luces puntuales y *spot* (`F3-02`, `F13-03a`). *DoD:* Escena de estrés con >500 luces dinámicas manteniendo frame-time estable en Vulkan y Metal.

- [ ] **F15-03 — GPU-Driven Culling y Hi-Z Occlusion**:
  - [ ] **F15-03a** `[arch: deep]`: Mover el *Frustum Culling* y la selección de LODs (`F5-03a`, `F12-02a`) a *Compute Shader*, generar pirámide *Hi-Z* desde el Depth Reverse-Z para *Occlusion Culling* y emitir la escena mediante buffers `DrawIndexedIndirect`. *DoD:* Reducción medible de *draw calls* y triángulos procesados en escenas densas frente al culling en CPU.

---

## Fase 16: Evolución Avanzada del Sistema de Partículas PSY (Post-MVP) — Spec: `docs/PLAN_PSY.md` §7

*Expansión opcional del sistema `.psy` completado en Fase 6. `F16-01a` puede adelantarse de forma independiente en cualquier momento; `F16-01b` requiere los Compute Pipelines y `DrawIndirect` de `F15-01`.*

- [ ] **F16-01 — Data Interfaces de Mundo, Presupuestos y Backend GPU-Driven**:
  - [ ] **F16-01a** `[arch: std]` `[asan]`: Implementar *Data Interfaces* de mundo en CPU (`CDynamicBVH` de `F4-01` y `StaticMeshCollider` de `F10-01a` para colisiones/consultas, *Skeletal/Static Mesh Sampling* sobre `F5-01`/`F1-04`), `RenderModule:Light`/`Decal` (conectado a `F3-02`/`F15-02` y `F13-03b`), LODs por distancia y presupuestos globales conectados a `SGraphicsSettings` (`F12-01`). Ver `docs/PLAN_PSY.md` §7.1. *DoD:* Test headless validando muestreo de mallas/esqueletos, colisiones contra BVH y recorte determinista al superar el presupuesto global.
  - [ ] **F16-01b** `[arch: deep]` `[asan]`: Implementar backend **GPU-Driven** sobre `F15-01` (Compute Shaders escribiendo en `GpuParticleRenderData` + `DrawIndirect`, Depth/SDF collisions y *Grid2D/3D*) desde el mismo formato `.psy`, extendiendo el codec `.psyb` (`F8-01b`) y `engine_cooker` (`F8-02`) con los metadatos de kernels GPU. Ver `docs/PLAN_PSY.md` §7.2. *DoD:* Simulación de >200k partículas en GPU en Vulkan y Metal desde `.psy`/`.psyb` con colisiones contra profundidad y sin desincronización de barreras.

---

## Fase 17: Sistemas de Mundos 3D Complejos (Bajo Demanda por Género)

*Sistemas independientes entre sí para juegos 3D de interior/multinivel, mundos continuos sin cargas o físicas articuladas. Activar solo los que requiera cada proyecto.*

- [ ] **F17-01 — Navegación 3D (NavMesh con Recast/Detour)**:
  - [ ] **F17-01a** `[arch: std]` `[asan]`: Integrar generación offline/editor de NavMesh 3D (`Recast`, compatible con varios pisos, rampas y *off-mesh links* de salto/escalera), codec binario `.navb` en `CAssetCodecRegistry` (`F8-01a`) y `engine_cooker` (`F8-02a`), y consultas runtime vía `Detour` sin asignaciones por frame. *DoD:* Test headless cargando `.navb` y resolviendo 500 rutas multinivel en paralelo en `CJobSystem` bajo ASan.
  - [ ] **F17-01b** `[direct]`: Implementar componente ECS `NavMeshAgent` (seguimiento de ruta, evitación local básica y sincronización con `Transform`/animación `F10-02`) más visualización del NavMesh en el Debug Renderer (`F4-05b`). *DoD:* Agentes navegando escaleras y pasarelas estrechas evitando atascos en escena de validación.

- [ ] **F17-02 — Escenas Aditivas y Streaming de Sub-niveles**:
  - [ ] **F17-02a** `[arch: std]` `[asan]`: Extender `CSceneManager` (`F7-05b`) para soportar carga/descarga **aditiva** de múltiples sub-escenas simultáneas en background sobre `CAssetManager` (`F5-00c`) y `.pak` (`F8-03a`), gobernadas por volúmenes *Trigger* (`F10-01b`) o distancia al jugador con presupuesto de instanciación por frame (evitando picos de CPU al activar entidades). *DoD:* Test headless cargando y descargando 20 sub-escenas aditivas consecutivas verificando 0 entidades huérfanas, 0 fugas y *frame-time* acotado bajo ASan.

- [ ] **F17-03 — Físicas Articuladas: Constraints, Joints y Ragdolls**:
  - [ ] **F17-03a** `[arch: deep]` `[asan]`: Extender el solver de impulsos secuenciales de `CPhysicsWorld` (`F4-04`) con restricciones articuladas (*Distance*, *Ball-Socket/Spherical*, *Hinge* con límites angulares y motores opcionales) en formato DOD. *DoD:* Test headless validando estabilidad de cadenas, péndulos y puertas con bisagra bajo perturbaciones fuertes sin explosión numérica.
  - [ ] **F17-03b** `[direct]` `[asan]`: Implementar componente `RagdollComponent` mapeando huesos de `SkeletonAsset` (`F5-01`) a cuerpos rígidos + *joints* con transición suave desde animación (`F10-02`) a física activa y desactivación por reposo (*sleeping*). *DoD:* Personaje esquelético pasando de animación activa a ragdoll y estabilizándose sobre `StaticMeshCollider` (`F10-01a`) sin fugas bajo ASan.

---

## Fase 18: Destrucción de Entornos (2.5D + Pre-Fracturados) y Pathfinding Dinámico

*Terreno deformable 2.5D, navegación por Flow Fields y props pre-fracturados en runtime. No prioritario hasta que un juego concreto lo requiera.*

- [ ] **F18-01 — Terreno Deformable 2.5D (Heightmap + Colisión)**:
  - [ ] **F18-01a** `[arch: std]` `[asan]`: Implementar grid contiguo de alturas (`HeightmapField`), operaciones de deformación (cráteres/excavación) y seguimiento de *dirty chunks* + test headless de consulta de altura y normal.
  - [ ] **F18-01b** `[direct]`: Implementar actualización incremental del *vertex buffer* / *displacement* en el `RenderGraph` (solo chunks sucios) y colisión contra el heightmap en `CPhysicsWorld` (`F4-04`).

- [ ] **F18-02 — Pathfinding Dinámico (Flow Fields / Grid de Costes)**:
  - [ ] **F18-02a** `[arch: deep]` `[asan]`: Implementar mapa de costes sincronizado con el heightmap y obstáculos estáticos/destructibles + generador de *Integration Field* y *Flow Field* (Dijkstra/BFS en array plano sin asignaciones por frame, ejecutable en `CJobSystem` de `F5-00`). *DoD:* Test headless verificando que al abrir un hueco o crear un cráter las rutas se actualizan y los agentes flanquean.
  - [ ] **F18-02b** `[direct]`: Implementar componente `FlowFieldAgent` en ECS (diferenciado de `NavMeshAgent` de `F17-01b`) + sistema de *steering* básico (paralelizado con `ParallelFor`) y visualización del Flow Field en el Debug Renderer (`F4-05b`).

- [ ] **F18-03 — Props Pre-Fracturados (Destrucción en Runtime)**:
  - [ ] **F18-03a** `[arch: std]`: Implementar asset/componente `DestructibleProp` (malla intacta + sub-chunks pre-fracturados) con transición vía `CCommandBuffer` diferido al superar el umbral de daño (desactiva intacto, instancia fragmentos con `PhysicsBodyHandle` en capa de escombros e impulso radial).
  - [ ] **F18-03b** `[direct]` `[asan]`: Implementar notificación al mapa de costes del pathfinding (liberar celdas bloqueadas al romperse un muro) + reciclaje/despawn de escombros por tiempo respetando el presupuesto de cuerpos rígidos de `SGraphicsSettings` (`F12-01`).

- [ ] **F18-04 — Integración de Binarización, Cooker y Prefabs**:
  - [ ] **F18-04a** `[direct]` `[asan]`: Registrar los codecs genéricos de `HeightmapField` (`.hmapb`) y `DestructibleProp` (`.destrb`) en `CAssetCodecRegistry` (`F8-01a`) y `engine_cooker` (`F8-02a`), asegurando compatibilidad con `CPrefabAsset` (`F7-03a`), `CSceneManager` (`F7-05b`) y builds `shipping` (`F8-03b`). *DoD:* Test headless de *round-trip* binario y carga de una escena destructible desde `.pak` bajo ASan.

---

## Fase 19: Frontera AAA / Experimental (Solo bajo demanda)

*Tecnologías de alto coste de ingeniería o que alteran contratos estructurales del motor. Evaluar únicamente si un juego concreto las exige.*

- [ ] **F19-01 — Iluminación Global Dinámica (DDGI / Radiance Cascades)** `[arch: deep]`: Rebote de luz difusa en tiempo real sin *ray tracing* por hardware mediante volumen de sondas/cascadas en *Compute Shaders* (`F15-01`) dentro de `CRenderGraph`.
- [ ] **F19-02 — Mesh Shaders / Meshlets** `[arch: deep]`: Geometría dividida en *clusters* de 64–128 triángulos con *culling* por triángulo (impacto alto en `MeshAsset`, importadores, codec `.meshb` de `F8-01b`/`F12-02a` y compatibilidad con GPUs antiguas).
- [ ] **F19-03 — Scripting Embebido (Lua / AngelScript)** `[arch: std]`: Iteración de gameplay sin recompilar C++ apoyándose en la reflexión ECS (`F1-01`; innecesario si el gameplay se desarrolla en C++).
- [ ] **F19-04 — Networking y Rollback ECS** `[arch: deep]` `[asan]`: Multijugador con replicación de estado o predicción de cliente exigiendo determinismo estricto y serialización completa de físicas y gameplay por *tick*.