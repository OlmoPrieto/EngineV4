# Estado del Motor 3D

- **Fase actual:** Fase 5 (Job System, Animación Esquelética y Partículas)
- **Siguiente tarea:** F5-01b (Extracción de esqueletos y clips desde `ufbx` al formato interno unificado)
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3 y 4 completas; F5-00a, F5-00b, F5-00c y F5-01a completadas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F5-01a` (`[arch: std]`):
  - `SkeletonHandle` y `AnimationClipHandle` en `include/scene/SceneHandles.h`.
  - `assets::CSkeletonAsset` (`include/assets/SkeletonAsset.h`, `src/assets/SkeletonAsset.cpp`) y `assets::CAnimationClip` (`include/assets/AnimationClip.h`, `src/assets/AnimationClip.cpp`) con evaluación determinista de pose (`Evaluate`, `EvaluateClip`, `ComputeSkinningMatrices`, soporte `Step`/`Linear`/`CubicSpline`).
  - Interfaz `assets::IAnimationImporter` (`include/assets/AnimationImporter.h`) e implementación `assets::CGltfAnimationImporter` (`include/assets/GltfAnimationImporter.h`, `src/assets/GltfAnimationImporter.cpp`) sobre `fastgltf`.
  - Cubierto por `tests/assets/test_skeletal_animation.cpp` (`test_skeletal_animation` en `CMakeLists.txt`), verificando pose en `t = 0.5s` sin NaNs.
  - Verificado con `cmake --build --preset debug` (0 warnings nuevos) y `ctest --preset debug -Q --output-on-failure` (PASS).
