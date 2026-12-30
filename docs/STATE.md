# Estado del Motor 3D

- **Fase actual:** Fase 6 (Sistema de Partículas PSY)
- **Siguiente tarea:** F6-03b
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3, 4 y 5 completas; F6-01 y F6-02 completas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F6-03a` (`[arch: deep]`):
  - Definido `GpuParticleRenderData` en SSBO con ring-buffer (`PsyRenderTypes.h/.cpp`), `PsyRenderPass` (`PsyRenderPass.h/.cpp`), extracción de datos en `PsyEmitter`, precalentado de PSOs y pases Opaco/`AlphaTest` y Transparente en `RenderGraph`.
  - Añadido soporte de Depth para Soft Particles (Vulkan `DEPTH_STENCIL_READ_ONLY` / Metal copia de profundidad), Vertex Pulling con `indexCountPerSprite` variable y shaders `psy_particle.vert`/`.frag`/`.metal`.
  - Añadido `tests/psy/PsyRenderTests.cpp` registrado en `CMakeLists.txt` (`test_psy_render` / `F6_03a_PsyRender_tests`), documentada la arquitectura en `docs/ARCHITECTURE.md` y marcada `F6-03a` como `[x]` en `docs/PLAN.md`.
