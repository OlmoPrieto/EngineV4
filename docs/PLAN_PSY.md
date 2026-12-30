# Especificación Técnica — Sistema de Partículas PSY (`.psy`)

Documento de referencia para la **Fase 6** de `PLAN.md`. Define los contratos de memoria, ejecución, renderizado y autoría declarativa del sistema de VFX de `EngineV4` (C++20, sin RTTI, DOD, Vulkan + Metal, Reverse-Z, Right-Handed).

---

## §1. Memoria SoA, Compactación e Identidad (`F6-01a`)

* **`ChannelStore` dinámico:** Almacenamiento *Struct of Arrays* alineado a 32/64 bytes. Sin layout fijo ni campo comodín `extra`: cada `ParticleSet` reserva únicamente los canales que sus módulos leen o escriben.
* **Namespaces de atributos:** `System.` (globales del efecto), `Set.` (del emisor) y `Particle.` (por partícula).
* **Identidad y aleatoriedad determinista:**
  * Canal `ParticleID` (`uint32_t` monótono) para samplers estables (`ParticleHash`, `RandomSubUV`) inmunes al reordenamiento de índices.
  * Canal `ribbonId` (`uint32_t`) para marcar cortes entre cintas independientes dentro de un mismo `ParticleSet`.
  * PRNG ligero por instancia/set (**PCG32**) inicializado con `seed` configurable (sin estado global, 100 % seguro en `CJobSystem`).
* **Capacidad acotada y *overflow*:** `maxParticles` preasignado al instanciar (cero asignaciones por frame). Políticas de *overflow*: `DropNew` (por defecto) o `RecycleOldest`.
* **Buffers *Transient*:** Buffers temporales en pila (L1) por *chunk* de **64–128 partículas** para pasar resultados intermedios entre módulos sin tocar el SoA principal.
* **Modos de compactación (sin flag `alive`):**
  1. **`OverwriteAndPop` (por defecto):** Partículas vivas siempre contiguas en `[0 .. aliveCount - 1]`. Al morir `i`, se sobrescribe con `aliveCount - 1` y se decrementa `aliveCount`.
  2. **`RingBufferFIFO` (para sets con `RenderModule:Ribbon`):** Mantiene orden cronológico de nacimiento. Si los nodos tienen lifetimes distintos, un nodo muerto se marca oculto (`alpha = 0` / *flag* de render) hasta que sale por cabeza.
  * **Iterador unificado de *spans*:** Ambos modos exponen **1 o 2 *spans* contiguos** (`[0..alive)` en `OverwriteAndPop`; `[head..capacity)` y `[0..tail)` en `RingBufferFIFO` con *wrap-around*) para iterar en *chunks* sin ramas por partícula.

---

## §2. Ciclo de Vida, Reloj, Eventos y Contrato de *Tick* (`F6-01b`)

* **Separación `Asset` vs. `Instance`:**
  * `ParticleSystemAsset`: inmutable y compartido (definición de sets, módulos, LUTs, bytecode, materiales).
  * `ParticleSystemInstance`: estado mutable en runtime (`ChannelStore`, relojes, transforms, PRNG, `EventRingBuffer`).
* **Jerarquía y políticas:** `ParticleSystem -> ParticleSet[] -> ParticleModule[]`. Duración, *loop*, espacio de simulación (`Local` / `World`) y política de finalización (`Kill` vs. `Complete`) configurables en ambos niveles.
* **Máquina de estados y *pooling*:** `Playing`, `Paused`, `Stopping` (cesa emisión respetando `Kill`/`Complete`), `Stopped`, más flag `autoDestroy` y *pool* de instancias para efectos *one-shot*.
* **Reloj y paso de tiempo:** Soporte de `scaledDt` (pausa/*slow-mo*) y `unscaledDt`, *fixed-step* opcional con límites `maxDt` y `maxFixedSteps` (protección anti *spiral of death*).
* **Contratos de extensión:**
  * `VfxBlackboard` / `IDataProvider`: interfaz para leer parámetros de gameplay hoy y conectar `CDynamicBVH`, *Skeletal Meshes* o audio en `F6-05a`.
  * `EventRingBuffer` con **doble buffer *lock-free*** por `ParticleSet`: el frame $N$ lee eventos escritos en el frame $N - 1$ y escribe los nuevos en el buffer alterno, eliminando *data races* en `CJobSystem`.
* **Orden determinista del *tick* por `ParticleSet`:**
  1. Avance de reloj y *warmup* (solo al arrancar).
  2. Emisión (`SpawnRate`, `Bursts` con *sub-stepping* y eventos del buffer de lectura).
  3. `Initializers` sobre los *spans* recién nacidos.
  4. Envejecimiento (`age += dt`) y pasada de muerte (`OverwriteAndPop` / `RingBufferFIFO` + escritura de *Death Events*, con guarda para `lifetime == 0` evitando división por cero en `NormalizedAge`).
  5. `Updaters` en el orden declarado en el `.psy` (reiniciando acumulador `acc` antes de fuerzas).
  6. Integración **Euler semi-implícita** (`vel += acc * dt`, `pos += vel * dt`, `rot += angVel * dt`).
  7. Actualización de AABB y empaquetado/ordenado hacia el SSBO de render.

---

## §3. Esquema `.psy`, Pre-horneado y *Hot-Reload* (`F6-01c`)

* **Formato declarativo JSON (`.psy`):** Legible y semántico, optimizado para autoría e iteración directa con IA (sin coordenadas de grafo visual).
* **Pre-horneado al cargar:**
  * `CurveLUT` y `ColorGradientLUT` (colores lineales HDR admitiendo valores $> 1.0$) pre-sampleados a 64–128 `float`s para evaluación `lerp` vectorizable en runtime.
  * *Hook* de compilación extensible en el loader para que `F6-02c` compile expresiones a bytecode sin reescribir el flujo de carga.
* **Validación tolerante a fallos:** Comprueba nombres de canales, tipos y rangos reportando campo y motivo; ante error, mantiene *rollback* a la última versión válida (o fallback seguro) sin cerrar el editor.
* **Hot-Reload (<100 ms):** *File watcher* compatible con `CAssetManager` asíncrono (`F5-00c`) que reconstruye el nuevo asset en un buffer temporal y realiza el *swap* en el hilo principal sin invalidar los `Handle<T>` de las instancias vivas.

---

## §4. Emisores, `DataSamplers` y Bytecode VM (`F6-02`)

### §4.1 Emisores e Interfaz Unificada (`F6-02a`)
* **`ParticleModule:Emitter`:** *Spawn rate* continuo + *bursts*; *shapes* (`Point`, `Sphere`, `Box`, `Cone`, `Ring`) con distribución `0–100%` (volumen completo → superficie/borde).
* **Movimiento del emisor:** *Sub-stepping* interpolando `prevTransform -> currentTransform` para evitar discontinuidades en objetos rápidos, `inheritVelocityFactor` y política configurable de propagación de escala del `Transform` padre.
* **`Initializer` y `Updater` unificados:** Misma interfaz ejecutada por *chunks* sobre el iterador de 1–2 *spans* de §1 (recién nacidos vs. vivos).

### §4.2 Catálogo de `DataSamplers` por Chunks (`F6-02b`)
Procesados en bloques de 64–128 partículas (SIMD-friendly), despachando cada `ParticleSet` activo como Job independiente en `CJobSystem`. Soportan `InterpolationModes`: `DeltaTime`, `SystemLifetime`, `SetLifetime`, `ParticleLifetime` y atributo normalizado.
* **Generación:** `Constant`, `UniformRandom`, `GaussianRandom`, `WeightedChoice`, `ParticleHash` (vía `ParticleID`).
* **Curvas y remapeo:** `Linear` (con *easing* `SmoothStep`/`EaseIn`/`EaseOut`), `CurveLUT`, `ColorGradientLUT` (HDR), `Remap`.
* **Ruido y movimiento orgánico:** `CurlNoise3D`, `SimplexNoise` (1D/3D), `Oscillator` (`Sin`/`Triangle`/`Sawtooth`).
* **Cinemática, fuerzas y orientación (`Local`/`World`):** `Gravity` (fuerza constante direccional), `Drag`, `AngularVelocity` + `AngularDrag`, `PointForce` (Attractor/Repulsor con atenuación), `Vortex`, `RotationFacingVelocity`, `StretchByVelocity`.
* **Texturas y externo:** `Flipbook` (con `frameBlending` y `Clamp` UV por celda anti-*bleeding*), `RandomSubUV` (vía `ParticleID`), `BlackboardParam`.

### §4.3 `ExpressionBytecode` (`F6-02c`)
* Parser de expresiones legibles en el `.psy` (ej. `"lerp(0.2, 1.5, clamp(length(Particle.Vel) / 10.0, 0.0, 1.0))"`) conectado al *hook* de §3.
* Compilado a bytecode plano ejecutable sobre *chunks* SIMD: aritmética, trigonometría, `dot`, `cross`, `normalize`, `min`/`max`, `clamp`, `step` y `select` (condicional sin ramas).

---

## §5. Pipeline de Renderizado Moderno (`F6-03`)

### §5.1 Infraestructura SSBO, `RenderGraph` y *Soft Particles* (`F6-03a`)
* **Layout fijo `GpuParticleRenderData`:** Almacenado en SSBO con **ring-buffer por *frame-in-flight*** (`F0-03`). Contrato diseñado para que un Compute Shader en `F6-05b` escriba directamente en el mismo buffer y lance `DrawIndirect`.
* **Múltiples `RenderModules` por `ParticleSet`** leyendo de la misma simulación.
* **Precalentado de *PSOs*:** Ubershader o compilación de variantes por modo de *blend* al cargar el `.psy` para evitar *hitches*.
* **Separación de pases en `RenderGraph` (GLSL + MSL, Reverse-Z, Right-Handed):**
  * **Pase Opaco / `AlphaTest`:** `Depth Test GREATER_OR_EQUAL`, `Depth Write = true`.
  * **Pase Transparente:** `AlphaBlend`, `Additive`, `PremultipliedAlpha`; `Depth Test GREATER_OR_EQUAL`, `Depth Write = false`, `CullMode = None`.
* **Soft Particles (*Depth Fade*):** Linearización de profundidad Reverse-Z:
  * **Vulkan:** Transición del *depth attachment* a `DEPTH_STENCIL_READ_ONLY` en el pase transparente.
  * **Metal:** Copia/resolución previa del *depth buffer* opaco a textura de lectura antes del pase transparente.
* **Vertex Pulling (sin Geometry Shaders):** Draw call indexado/pulling preparado para `indexCountPerSprite` variable (6 índices por defecto para quad; extensible a polígonos *Cutout* en §5.3).

### §5.2 Billboards, Iluminación y Shaders Procedurales (`F6-03b`)
* **Modos de alineamiento:** `CameraFacing`, `VelocityAligned`/`Stretched`, `WorldAligned` (plano XZ/normal) y `Axial` (giro en eje fijo).
* **Pivote y rotación:** `pivot` XY configurable y rotación 2D (`roll`).
* **Iluminación:** Modo *Unlit* HDR por defecto + modo *Lit* opcional leyendo el SSBO de luces de `F3-02`.
* **Primitivas procedurales en Fragment Shader:** Círculo suave, anillo, destello de 4 puntas, ruido simplex/voronoi (fuego/humo) y erosión por alfa (*dissolve*), además de texturas Bindless y Flipbooks con *frame blending* y `Clamp` UV.

### §5.3 Sorting de Transparencias y *Particle Cutouts* (`F6-03c`)
* **Sorting a dos niveles:**
  1. Global entre `ParticleSets`/`ParticleSystems` transparentes por `distancia + sortPriority`.
  2. Intra-set sin reordenar el SoA: ordenar array ligero `{distancia, índice}` y hacer *gather* ordenado al rellenar el SSBO.
* **Particle Cutouts:** Polígono ajustado de 6–8 vértices para reducir *overdraw* en móvil, alimentando `indexCountPerSprite` de §5.1. Origen determinista: definido explícitamente en el `.psy` (coordenadas normalizadas `[0, 1]`) o precalculado al cargar la textura mediante *convex hull* sobre su canal alfa (con fallback automático a quad de 6 índices).

### §5.4 `RenderModule:Mesh` y `RenderModule:Ribbon` (`F6-03d`)
* **`RenderModule:Mesh`:** Hardware instancing leyendo transform 3D, rotación 3D y color por `instanceID` desde el SSBO (en pase opaco o transparente según material).
* **`RenderModule:Ribbon`:** Lee el `RingBufferFIFO` de §1 mediante SSBO + Vertex Pulling, conectando solo nodos consecutivos que compartan el mismo `ribbonId` y generando UVs estiradas a lo largo de la cinta.

---

## §6. Producción, ECS y Editor (`F6-04`)

### §6.1 Sub-Emitters, *Warmup* y *Culling* (`F6-04a`)
* **Event Handlers / Sub-Emitters:** Consumen el buffer de lectura del `EventRingBuffer` (§2) para eventos `Death`, `Location` y `Collision` (contrato listo para BVH), disparando *bursts* en sets hijos sin *data races*.
* **Warmup:** Pre-simulación determinista de $N$ segundos al instanciar usando pasos fijos.
* **Frustum Culling por AABB (integrado con `F5-03a`):**
  * `Fixed Bounds`: caja definida en el `.psy` (coste mínimo, listo para GPU).
  * `Dynamic Bounds`: recalculado en CPU sumando *padding* del tamaño máximo del sprite/malla, con fallback seguro cuando `aliveCount == 0`.

### §6.2 Integración ECS, Editor y Validación (`F6-04b`)
* **`ParticleSystemComponent`** en ECS y controles de previsualización en ImGui: `Play`, `Pause`, `Restart`, `Burst`, recarga `.psy` y **`Scrubbing` determinista** (al mover el slider a tiempo $t$, se resetea la instancia a su `seed` y se re-simula desde $0$ hasta $t$ en pasos fijos reutilizando `Warmup` de §6.1).
* **Debug y métricas:** Dibujo de *shapes* de emisión y AABBs en `F4-05b`; partículas vivas/capacidad, tiempo CPU por worker y bytes subidos al SSBO en `F5-03c`.
* **Batería de 3 efectos `.psy` de validación (generados por IA):**
  1. Explosión con sub-emitters (chispas al morir).
  2. Fuego procedural (`CurlNoise3D` + `ColorGradientLUT` HDR + *soft particles*).
  3. Impacto con `RenderModule:Ribbon`.

---

## §7. Evolución Futura — Puertas Abiertas (`F6-05`)

* **§7.1 Mundo en CPU y Escalabilidad (`F6-05a`):** Colisiones contra `CDynamicBVH` (`F4-01`) y *Skeletal/Static Mesh Sampling* (`F5-01`) vía `IDataProvider`; `RenderModule:Light` y `RenderModule:Decal`; LODs de simulación por distancia y presupuestos globales de partículas.
* **§7.2 Backend GPU-Driven (`F6-05b`):** Compilación del mismo JSON `.psy` a Compute Shaders escribiendo en `GpuParticleRenderData` + `DrawIndirect`, colisiones por Depth Buffer/SDF y *Grid2D/3D* con *Simulation Stages*.