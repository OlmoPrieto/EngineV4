# Estado del Motor 3D

- **Fase actual:** Fase 6 (Sistema de Partículas PSY)
- **Siguiente tarea:** F6-03c
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3, 4 y 5 completas; F6-01 y F6-02 completas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F6-03b` (`[direct]`):
  - Implementados modos de *Billboard* (`CameraFacing`, `VelocityAligned`, `WorldAligned`, `Axial`), `pivot`/`roll`, modo *Lit* opcional (`F3-02`), primitivas procedurales en Fragment Shader y *Flipbook blending* con `Clamp` UV en `PsyRenderTypes.h/.cpp`, `PsyRenderPass.h/.cpp` y shaders (`psy_particle.vert`/`.frag`/`.metal`).
  - Ampliado `tests/psy/PsyRenderTests.cpp` (`F6_03a_PsyRender_tests`) y verificada la suite completa en `debug` (44/44 tests).
