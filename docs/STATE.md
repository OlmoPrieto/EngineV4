# Estado del Motor 3D

- **Fase actual:** Fase 6 (Sistema de Partículas PSY)
- **Siguiente tarea:** F6-01a
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3, 4 y 5 completas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F5-03c` (`[direct]` `[asan]`):
  - Implementado `CMetricsPanel` (`include/editor/MetricsPanel.h`, `src/editor/MetricsPanel.cpp`) en ImGui con telemetría de draw calls, triángulos, tiempos por pase (`RenderGraph`, `PbrPass`, `ShadowPass`, `CubeOrbitDemo`) y ocupación de workers en `CJobSystem`.
  - Añadido `tests/editor/test_metrics_panel.cpp` registrado en `CMakeLists.txt` (`test_metrics_panel` / `F5_03c_MetricsPanel_tests`).
  - Verificado con `cmake --build --preset debug && ctest --preset debug -Q --output-on-failure` (exit 0) y `cmake --build --preset debug-asan --target test_metrics_panel && ctest --preset debug-asan -R "F5_03c_MetricsPanel_tests" -Q --output-on-failure --no-tests=error` (exit 0), 0 warnings nuevos en los archivos de la tarea.
