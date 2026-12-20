# Estado del Motor 3D

- **Fase actual:** Fase 1 (Sparse Set ECS y Pipeline de Assets)
- **Siguiente tarea:** F1-03 (AssetManager e Interfaz de Importación)
- **Estado:** EN PROGRESO (Fase 0 completa: F0-01 a F0-05; Fase 1: F1-01 y F1-02 completadas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F0-05` (Render Graph ligero: primitivas RHI `EResourceState`/`ELoadOp`/`EStoreOp`/`RGBarrierDesc`/`RGRenderPassDesc` y hooks `EmitRenderGraphBarriers`/`BeginRenderGraphPass`/`EndRenderGraphPass` en `IRenderDevice`; `CRenderGraph` con recursos externos y transitorios con caché entre frames, ordenamiento topológico determinista de Kahn, detección de ciclos y emisión automática de barreras; implementación en `VulkanDevice.cpp` con `vkCmdPipelineBarrier`, en `MetalDevice.mm` con `MTLRenderPassDescriptor` y en `HeadlessDevice.cpp`; demo 3D `CCubeOrbitDemo` + `COrbitCamera` ejecutable vía `--demo-cube`; 7/7 suites CTest pasando incluyendo `render_graph_tests` y compilación MSBuild `Win/EngineV4.vcxproj` `Debug|x64` sin errores). Pendiente verificación en macOS/iOS para `MetalDevice.mm` y prueba visual interactiva con `--demo-cube --play-vulkan`.
