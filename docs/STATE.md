# Estado del Motor 3D

- **Fase actual:** Fase 0 (RHI Moderno)
- **Siguiente tarea:** F0-04 (Infraestructura Bindless)
- **Estado:** EN PROGRESO (F0-01, F0-02, F0-03, F1-01 y F1-02 completadas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F0-03` (RHI 3D: Depth Buffer `D32_SFLOAT` Reverse-Z `GREATER_OR_EQUAL`, backface culling CCW con viewport negativo en Vulkan vía `VK_KHR_maintenance1`, buffers estáticos y ring-buffers persistentemente mapeados con `CRingAllocator` para Vertex/Index/Storage, `Pipeline3D`, push constants y `DrawIndexed` en `VulkanDevice.cpp`, `MetalDevice.mm` y `HeadlessDevice.cpp`, más shaders base `mesh.vert`/`mesh.frag`/`mesh.metal`). Verificado build MSBuild (Debug y Release x64) de `Win/EngineV4.vcxproj` con compilación SPIR-V (`glslc`) y las 5 suites Catch2 (`core_math_tests`, `core_containers_tests`, `ecs_tests`, `scene_tests`, `render_ring_tests`) pasando al 100%. Pendiente verificación en macOS/iOS para `MetalDevice.mm` y prueba en ejecución con Vulkan Validation Layers en una escena 3D (F0-05).
