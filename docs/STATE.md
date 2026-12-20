# Estado del Motor 3D

- **Fase actual:** Fase 1 (Sparse Set ECS y Pipeline de Assets)
- **Siguiente tarea:** F1-05a (Definir el esquema JSON de `.mat` — albedo, metallic, roughness, normal, emissive, factores escalares, alpha mode — y su loader)
- **Estado:** EN PROGRESO (Fase 0 completa: F0-01 a F0-05; Fase 1: F1-01, F1-02, F1-03 y F1-04 completa — F1-04a, F1-04b y F1-04c)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F1-04c` (cerrando `F1-04`): `CFbxMeshImporter` sobre `ufbx` en `include/assets/FbxMeshImporter.h` + `src/assets/FbxMeshImporter.cpp`, normalizado a Right-Handed Y-Up en metros con `ufbx_triangulate_face`, `material_parts` por `MeshSubmesh`, deduplicación de vértices, manejo de reflexiones (`det < 0`), RAII sobre `ufbx_scene` y tests headless en `tests/assets/test_mesh_importers.cpp` (402 assertions en 7 test cases incluyendo `.obj`, `.gltf`, `.glb`, `.fbx` e integración con `CAssetManager`). Verificado con 10/10 suites CTest pasando en `build/ninja-debug` (Clang C++20 `-Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti`, 0 warnings/errores). Pendiente `F1-05a`.
