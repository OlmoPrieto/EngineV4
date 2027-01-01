# Estado del Motor 3D

- **Fase actual:** Fase 6 (Sistema de Partículas PSY)
- **Siguiente tarea:** F6-05a (opcional/post-MVP) o Fase 7 (F7-01a)
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3, 4 y 5 completas; F6-01 a F6-04 completas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F6-04b` (`[direct]` `[asan]`):
  - Integrado `SParticleSystemComponent` + `CParticleSystemEcsSystem` en ECS (`include/psy/ParticleSystemComponent.h`, `src/psy/ParticleSystemComponent.cpp`).
  - Añadido `PsyDebugDraw` (`include/psy/PsyDebugDraw.h`, `src/psy/PsyDebugDraw.cpp`) integrado con `CDebugDraw` (`F4-05b`).
  - Añadido `CParticleInspectorPanel` (`include/editor/ParticleInspectorPanel.h`, `src/editor/ParticleInspectorPanel.cpp`) con controles `Play/Pause/Restart/Burst`, `Scrubbing` determinista por reset + `Warmup`, editor de Blackboard y selector de presets demo.
  - Extendido `CMetricsPanel` (`include/editor/MetricsPanel.h`, `src/editor/MetricsPanel.cpp`) con telemetría PSY por frame y por ParticleSet (colapsado por defecto si `m_uActiveSystems == 0`).
  - Añadidos 3 efectos `.psy` de validación (`assets/vfx/fire_torch.psy`, `assets/vfx/explosion_impact.psy`, `assets/vfx/spell_trail.psy`) y suite `tests/psy/PsyEcsEditorTests.cpp` (`F6_04b_PsyEcsEditor_tests`).
  - Verificada la suite completa en `debug` (`ctest --preset debug -j4`: 46/46 tests pasados) y `debug-asan` (`test_psy_ecs_editor` / `F6_04b_PsyEcsEditor_tests`: pasado sin warnings nuevos ni fugas).
