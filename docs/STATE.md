# Estado del Motor 3D

- **Fase actual:** Fase 5 (Job System, Animación Esquelética y Partículas)
- **Siguiente tarea:** F5-03c (Panel de métricas en ImGui)
- **Estado:** EN PROGRESO (Fases 0, 1, 2, 3 y 4 completas; F5-00a, F5-00b, F5-00c, F5-01a, F5-01b, F5-02, F5-03a y F5-03b completadas)
- **Último Error:** Ninguno
- **Notas para la siguiente sesión:** Completada `F5-03b` (`[direct]`):
  - Añadido soporte de texturas comprimidas BC7 (`BC7_UNORM`/`BC7_SRGB`) y ASTC 4x4/6x6/8x8 (`ASTC_4x4_UNORM`/`SRGB`, `ASTC_6x6_UNORM`/`SRGB`, `ASTC_8x8_UNORM`/`SRGB`) en RHI (`include/render/Types.h`, `include/render/RenderDevice.h`, `include/render/Texture.h`, `include/render/Rhi3D.h`) y en los backends `HeadlessDevice`, `VulkanDevice`, `MetalDevice` y `MaterialBindlessSystem`.
  - Añadido soporte de carga de contenedores `.ktx` (KTX1/KTX2) y `.dds` (DX10 BC7) con niveles de mipmap comprimidos en `TextureAsset` y `TextureLoader` (`include/assets/AssetTypes.h`, `include/assets/TextureAsset.h`, `src/assets/TextureAsset.cpp`, `include/assets/TextureLoader.h`, `src/assets/TextureLoader.cpp`).
  - Añadido `tests/render/test_compressed_textures.cpp` registrado en `CMakeLists.txt`.
  - Verificado con `cmake --build --preset debug` (0 warnings nuevos en los archivos de la tarea) y `ctest --preset debug --output-on-failure` (36/36 PASS).
