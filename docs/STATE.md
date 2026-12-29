# Estado del Motor 3D

- **Fase actual:** Fase 5 (Job System, Animación Esquelética y Partículas)
- **Siguiente tarea:** F5-03a (Base del Sistema de Partículas `.psy`: loader `.psy` y estructura de datos SoA sin asignaciones por frame con actualización vía `ParallelFor`)
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3 y 4 completas; F5-00a, F5-00b, F5-00c, F5-01a, F5-01b y F5-02 completadas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F5-02` (`[arch: std]`):
  - Añadidos atributos `JOINTS_0` / `WEIGHTS_0` (`SkinnedVertex` / `SkinnedMesh` / `Rhi3D` + importadores `GltfMeshImporter` y `FbxMeshImporter`), componente `scene::SkinnedMeshRenderer` registrado en `SceneComponents`.
  - Implementado `render::CSkinningSystem` (`include/render/SkinningSystem.h`, `src/render/SkinningSystem.cpp`) con evaluación paralela de poses y paletas de huesos vía `ParallelFor` y subida a SSBO/buffer de instancias.
  - Integrado skinning en `PbrPass` y `ShadowPass` (shaders `pbr_skinned.vert/.metal`, `shadow_depth_skinned.vert/.metal` y backends Metal/Vulkan).
  - Añadido `tests/render/test_skinning.cpp` (`F5_02_Skinning_tests`) y actualizado `tests/scene/test_scene.cpp` (`8u` componentes registrados).
  - Verificado con `cmake --build --preset debug` (0 warnings nuevos) y `ctest --preset debug -Q --output-on-failure` (34/34 PASS).
