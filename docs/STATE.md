# Estado del Motor 3D

- **Fase actual:** Fase 6 (Sistema de Partículas PSY)
- **Siguiente tarea:** F6-03d
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3, 4 y 5 completas; F6-01 y F6-02 completas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F6-03c` (`[direct]`):
  - Implementado sorting de transparencias a dos niveles (global por set/distancia/layer + intra-set mediante buffer de índices ordenados sin reordenar SoA) en `PsyRenderPass` y `PsyRenderTypes`.
  - Implementados **Particle Cutouts** (`PsyCutout.h/.cpp`, `.psy` loader y *convex hull* alfa precalculado) alimentando `indexCountPerSprite` y vertex pulling en `psy_particle.vert` y `psy_particle.metal`.
  - Ampliado `tests/psy/PsyRenderTests.cpp` y verificada la suite completa en `debug` (`ctest --preset debug`: 44/44 tests pasados).
