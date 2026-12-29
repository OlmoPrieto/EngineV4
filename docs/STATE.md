# Estado del Motor 3D

- **Fase actual:** Fase 5 (Job System, Animación Esquelética y Partículas)
- **Siguiente tarea:** F5-03b (Soporte de texturas comprimidas en RHI/loader)
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3 y 4 completas; F5-00a, F5-00b, F5-00c, F5-01a, F5-01b, F5-02 y F5-03a completadas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F5-03a` (`[direct]`):
  - Implementado `render::CFrustumCuller` (`include/render/FrustumCuller.h`, `src/render/FrustumCuller.cpp`) con extracción de 6 planos (Gribb-Hartmann) y test de AABB SIMD-friendly en batches sobre array contiguo repartido con `ParallelFor`.
  - Integrado culling en `CPbrPass` (`include/render/PbrPass.h`, `src/render/core/PbrPass.cpp`).
  - Añadido `tests/render/test_frustum_culling.cpp` registrado en `CMakeLists.txt`.
  - Verificado con `cmake --build --preset debug` (0 warnings nuevos en los archivos de la tarea) y `ctest --preset debug --output-on-failure` (35/35 PASS).
