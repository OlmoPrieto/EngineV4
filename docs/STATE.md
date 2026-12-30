# Estado del Motor 3D

- **Fase actual:** Fase 6 (Sistema de Partículas PSY)
- **Siguiente tarea:** F6-02b
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3, 4 y 5 completas; F6-01 completa; F6-02a completa)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F6-02a` (`[arch: std]` `[asan]`):
  - Implementada la interfaz unificada `IParticleModule` / `IParticleEmitterShape` (`PsyModules.h/.cpp`) y `CPsyEmitter` (`PsyEmitter.h/.cpp`) con *spawn rate*, *bursts*, shapes 0–100% (Point, Sphere, Box, Cone, Circle), *sub-stepping* continuo, `inheritVelocityFactor` y escala padre sobre el iterador de 1–2 *spans* de `F6-01a`.
  - Actualizados `ParticleSystemAsset`, `ParticleSystemInstance`, `PsyLoader` y `docs/ARCHITECTURE.md`.
  - Añadido `tests/psy/PsyEmitterTests.cpp` registrado en `CMakeLists.txt` (`test_psy_emitter` / `F6_02a_PsyEmitter_tests`).
  - Verificado con `cmake --build --preset debug && ctest --preset debug -j 1 -Q --output-on-failure` (41/41 passed; nota: `F5_03c_MetricsPanel_tests` mostró flakiness por contención de CPU en ejecución paralela sin `-j 1`) y `cmake --build --preset debug-asan --target test_psy_emitter && ctest --preset debug-asan -R "F6_02a_PsyEmitter_tests" -Q --output-on-failure --no-tests=error` (1/1 passed, 0 fugas/errores en ASan).
