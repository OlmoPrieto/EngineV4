# Estado del Motor 3D

- **Fase actual:** Fase 1 (Sparse Set ECS y Pipeline de Assets)
- **Siguiente tarea:** F1-05b (Implementar loader de texturas `stb_image` + mipmaps, subida a tabla Bindless y validación renderizando una malla `.fbx` o `.obj` con un `.mat` custom)
- **Estado:** EN PROGRESO (Fase 0 completa: F0-01 a F0-05; Fase 1: F1-01, F1-02, F1-03, F1-04 completa y F1-05a)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F1-05a`: definido el esquema JSON v1 de `.mat` (`MaterialAsset`, `MaterialTextureSlot`, `EMaterialAlphaMode`) en `include/assets/MaterialAsset.h` + `src/assets/MaterialAsset.cpp` vinculado a `scene::MaterialHandle`, implementado `CMaterialLoader` (`IAssetLoader<MaterialAsset>`) sobre `nlohmann::json` privado (vía `FetchContent`, sin excepciones ni RTTI) en `include/assets/MaterialLoader.h` + `src/assets/MaterialLoader.cpp` con carga, validación y serialización *round-trip*, y verificados los tests headless en `tests/assets/test_material_asset.cpp` (271 assertions en 6 test cases incluyendo integración con `CAssetManager`). Compilación limpia completa en `build/ninja-debug` (Clang C++20 `-Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti`, 0 warnings/errores) con 11/11 suites CTest pasando. Pendiente `F1-05b`.
