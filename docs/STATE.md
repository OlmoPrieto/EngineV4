# Estado del Motor 3D

- **Fase actual:** Fase 5 (Job System, Animación Esquelética y Partículas)
- **Siguiente tarea:** F5-00c (Carga asíncrona en `CAssetManager` vía `CJobSystem` y `FlushPendingUploads()` en hilo principal)
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3 y 4 completas; F5-00a y F5-00b completadas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F5-00b` (`[arch: std]` `[asan]`):
  - `ecs::CCommandBuffer` (`include/ecs/CommandBuffer.h`, `include/ecs/CommandBuffer.inl`, `src/ecs/CommandBuffer.cpp`) con `SetOrderKey`/`GetOrderKey`, y `ecs::CRegistry` (`include/ecs/Registry.h`, `src/ecs/Registry.cpp`) con slots `alignas(64)` por worker thread (`ConfigureCommandBuffers`, `GetCommandBuffer`, `FlushCommandBuffers`, `ClearCommandBuffers`, `PendingCommandCount`), fast-path ascendente por slot y merge-path determinista por `(m_uOrderKey, m_uSlotIndex, m_uCommandIndex)` sin asignaciones en estado estacionario.
  - `scene::CTransformHierarchy::UpdateWorldTransforms(..., core::jobs::CJobSystem&, uint32_t)` (`include/scene/Transform.h`, `src/scene/Transform.cpp`) paralelizado por nivel de profundidad (`ParallelFor` por nivel con fallback inline).
  - `physics::CDynamicBVH::QueryRayClosest`/`QueryRayBatch` (`include/physics/DynamicBVH.h`, `src/physics/DynamicBVH.cpp`) y `physics::CPhysicsWorld::RaycastBatch` (`include/physics/PhysicsWorld.h`, `src/physics/PhysicsWorld.cpp`) paralelizados con `CJobSystem::ParallelFor` y sobrecargas `std::span` protegidas para `ENGINE_LEGACY_CPP17`.
  - Documentado en `docs/ARCHITECTURE.md` y cubierto por `tests/core/jobs/test_parallel_systems.cpp` (`F5_00b_ParallelSystems_tests` en `CMakeLists.txt`, 5 test cases / 117.742 assertions en C++20 y 113.840 en C++17).
  - Verificado en macOS (`cmake`/`ctest` no instalados): `bash Mac/build_mac.sh` PASS (exit 0, 0 warnings nuevos), `test_parallel_systems` PASS en Debug, ASan+UBSan y TSan (0 warnings, 0 leaks/UB/data races), y suite headless completa (31/31 en Debug; 30/31 en ASan+UBSan con el único fallo preexistente en `tests/assets/test_assets.cpp:85`).
