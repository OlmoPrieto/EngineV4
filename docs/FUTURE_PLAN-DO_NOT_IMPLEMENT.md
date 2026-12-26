# FUTURE_PLAN — Roadmap Post-F6 (NO IMPLEMENTAR)

> **ADVERTENCIA PARA AGENTES IA (`@architect`, `@architect_deep`, `@cpp_dev`, `@qa_agent`):**
> **NO implementar ninguna tarea ni preparar código especulativo de este documento.**
> Este archivo es exclusivamente un *backlog* de referencia para futuras versiones de **EngineV4** una vez completadas las Fases 0–6 de `PLAN.md`. Ignorar por completo durante la ejecución del plan activo salvo instrucción explícita del usuario.

---

## 1. Fase 7 (Candidata): Calidad Visual y Producción de Juegos

*Bloque de mayor retorno real para publicar juegos completos con EngineV4. Encaja **sin cambios de arquitectura** sobre los cimientos actuales (`CRenderGraph`, Bindless, `CAssetManager`, reflexión ECS y serialización JSON).*

### 1.1. IBL, HDR y Post-Procesado
* **Render Target HDR (`RGBA16F`):** cambiar el color attachment del pase 3D principal en `CViewport` de formato SDR a `RGBA16F`.
* **Image-Based Lighting (IBL):**
  * Generación/carga de *Irradiance Map* (difuso ambiental), *Prefiltered Environment Map* (especular por rugosidad) y *BRDF Integration LUT*.
  * Registro directo en la tabla Bindless global para que los metales PBR reflejen el entorno en lugar de verse apagados.
* **Pase de Post-Procesado en `CRenderGraph`:**
  * *Tone Mapping* (ACES Filmic o AgX) + conversión lineal $\to$ sRGB al final del frame.
  * *Bloom* físico (cadena de *downsample/upsample* en mipmaps).
  * Antialiasing en espacio de pantalla (FXAA / SMAA).

### 1.2. Audio Espacial 3D (`miniaudio`)
* Sustituir el *stub* de Audio de `F1-02` integrando `miniaudio` (single-header C, cero dependencias externas, compatible con `-fno-exceptions` y `-fno-rtti`).
* Componentes ECS (`AudioSource`, `AudioListener`) sincronizados con `Transform`.
* Mezclador básico por buses (Master, SFX, Música) y atenuación 3D por distancia.

### 1.3. Input System por Acciones (*Action Mapping*)
* Desacoplar eventos crudos de plataforma (teclado, ratón, gamepad, táctil móvil) de acciones lógicas (`"Move"`, `"Fire"`, `"Jump"`, `"Interact"`).
* Soporte para *bindings* configurables en JSON y contextos de entrada (Editor vs. Gameplay vs. Menú).

### 1.4. Play-In-Editor (PIE) y Sistema de Prefabs
* **Play-In-Editor:** aprovechar la serialización JSON de `F2-04b` para hacer *snapshot* en memoria del `CRegistry` al pulsar *Play* y restaurar el estado exacto al pulsar *Stop*.
* **Prefabs (`.prefab`):** serialización e instanciación reutilizable de sub-jerarquías ECS, integrada con el *Content Browser* (arrastrar y soltar en el viewport).

### 1.5. UI In-Game (HUD)
* Pase 2D dedicado al final del `CRenderGraph` (independiente de Dear ImGui) para menús de juego, barras de vida, texto con fuentes SDF/MSDF y controles táctiles en móvil.

---

## 2. Fase 8 (Candidata): Técnicas Gráficas Modernas y Workflow

*Mejoras de escalabilidad gráfica y velocidad de iteración. La mayoría son aditivas; las basadas en Compute solo requieren exponer **Compute Pipelines (`Dispatch`)** y **`DrawIndexedIndirect`** en el RHI (Vulkan + Metal).*

### 2.1. Cascaded Shadow Maps (CSM)
* Evolucionar el pase de `F3-03` de un único *Shadow Map* direccional a un `Texture2DArray` de 3–4 cascadas particionadas sobre el frustum de cámara.
* *Texel snapping* en el cálculo de matrices ortográficas para eliminar el *shadow shimmering* al mover la cámara.

### 2.2. Oclusión Ambiental en Espacio de Pantalla (SSAO / GTAO)
* Pase ligero en `CRenderGraph` leyendo el *Depth Buffer* Reverse-Z y normales para añadir sombreado de contacto en esquinas y bases de objetos.

### 2.3. Hot-Reloading de Shaders y Assets
* Vigilancia de marcas de tiempo en disco (solo en builds de Editor) para recompilar GLSL/MSL y recargar `.mat`, `.psy` y texturas en caliente.
* Aprovecha los `Handle<T>` generacionales de `CAssetManager` para sustituir el recurso interno sin invalidar referencias en el ECS.

### 2.4. Compute Shaders, Clustered Forward+ y GPU-Driven Rendering
* **Ampliación del RHI:** soporte de `ComputePipeline`, pases de cómputo en `CRenderGraph` y comandos `DrawIndexedIndirect`.
* **Clustered Forward+:** dividir el frustum en *clusters* 3D mediante *Compute Shader* para escalar de 64 a miles de luces puntuales/spot dinámicas en Forward.
* **GPU-Driven Culling:** mover el *Frustum Culling* y añadir *Hi-Z Occlusion Culling* en GPU rellenando buffers indirectos para reducir la escena a 1–2 *draw calls* por pase.

---

## 3. Frontera AAA / Experimental (Solo bajo demanda)

*Tecnologías de alto coste de ingeniería o que alteran contratos estructurales del motor. No recomendadas salvo que un proyecto concreto las exija.*

| Feature | Descripción | Impacto arquitectónico |
| :--- | :--- | :--- |
| **Iluminación Global (DDGI / Radiance Cascades)** | Rebote de luz difusa en tiempo real sin *ray tracing* por hardware. | Medio — requiere *Compute Shaders* y volumen de sondas/cascadas en `CRenderGraph`. |
| **Mesh Shaders / Meshlets** | Geometría dividida en *clusters* de 64–128 triángulos con *culling* por triángulo. | **Alto** — cambia el formato de `MeshAsset`, los importadores y deja fuera GPUs antiguas. |
| **Scripting embebido (Lua / AngelScript)** | Iteración de gameplay sin recompilar C++. | Medio — añade *bindings* sobre la reflexión ECS; innecesario si el desarrollo es solo en C++. |
| **Networking / Rollback ECS** | Multijugador con replicación de estado o predicción de cliente. | **Alto** — exige determinismo estricto y serialización completa de físicas y gameplay por *tick*. |