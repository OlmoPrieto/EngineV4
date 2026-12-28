# Estado del Motor 3D

- **Fase actual:** Fase 5 (Job System, Animación Esquelética y Partículas)
- **Siguiente tarea:** F5-01a (Definir `SkeletonAsset` y `AnimationClip` y extracción desde `fastgltf`)
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3 y 4 completas; F5-00a, F5-00b y F5-00c completadas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F5-00c` (`[direct]`):
  - `assets::EAssetState` (`Unloaded`, `Loading`, `Loaded`, `Failed`) en `include/assets/AssetTypes.h`, `IAssetLoader<T>::FinalizeUpload()` en `include/assets/AssetLoader.h`.
  - Carga asíncrona en `assets::CAssetManager` (`include/assets/AssetManager.h`, `src/assets/AssetManager.cpp`) despachando decodificación CPU en `core::jobs::CJobSystem`, devolviendo `Handle<T>` en estado `Loading`, y subiendo/finalizando en el hilo principal vía `FlushPendingUploads()`.
  - Cubierto por `tests/assets/test_async_assets.cpp` (`test_async_assets` en `CMakeLists.txt`).
  - Verificado con `/usr/local/bin/cmake --build --preset debug` (0 warnings nuevos) y `/usr/local/bin/ctest --preset debug -Q --output-on-failure` (PASS).
