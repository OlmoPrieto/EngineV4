# Estado del Motor 3D

- **Fase actual:** Fase 5 (Job System, Animación Esquelética y Partículas)
- **Siguiente tarea:** F5-02 (Skinning en GPU: atributos `JOINTS_0`/`WEIGHTS_0`, evaluación paralela de poses/paletas con `ParallelFor`, SSBO y Vertex Shader)
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3 y 4 completas; F5-00a, F5-00b, F5-00c, F5-01a y F5-01b completadas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F5-01b` (`[direct]`):
  - Implementado `assets::CFbxAnimationImporter` (`include/assets/FbxAnimationImporter.h`, `src/assets/FbxAnimationImporter.cpp`) sobre `ufbx`, extrayendo `CSkeletonAsset` (jerarquía de nodos, bind poses e inverse bind matrices) y `CAnimationClip` (muestreo de tracks TRS desde `ufbx_evaluate_anim` al formato interno unificado).
  - Añadidos tests headless en `tests/assets/test_skeletal_animation.cpp` (`test_skeletal_animation` en `CMakeLists.txt`), verificando carga de `.fbx` y evaluación de pose en `t = 0.5s` sin NaNs.
  - Verificado con `cmake --build --preset debug` (0 warnings nuevos) y `ctest --preset debug -Q --output-on-failure` (PASS).
