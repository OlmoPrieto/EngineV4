# Fase 8 — Binarización Estándar, `engine_cooker`, Empaquetado `.pak` y Preset `shipping`

## 1. Plan de Aislamiento por Oleadas (`git worktree`) sin Conflictos de Merge
Todos los contratos `.h` de la Fase 8 quedan fijados de antemano con pureza estricta en cabeceras runtime (**cero dependencias** de `ufbx`, `fastgltf`, `tinyobjloader`, `stb_image`, compiladores offline de shaders, `nlohmann::json` ni `include/editor/` en los lectores binarios) y particionados en submódulos disjuntos:

1. **Base secuencial (`F8-01a`):**
   - `include/core/config/ShippingConfig.h` + `include/assets/{BinaryContainer,BinaryStream,AssetCodecRegistry}.h` (más extensiones *inline* retrocompatibles en `AssetTypes.h`, `AssetLoader.h` y `AssetManager.h`).
   - Implementación: `src/assets/{BinaryContainer,BinaryStream,AssetCodecRegistry}.cpp`.
2. **Oleada 1 en paralelo (4 `git worktree` con `.cpp` 100% disjuntos):**
   - **`F8-01b` Grupo A (Geometría/Animación):** `include/assets/codecs/GeometryAnimCodecs.h` $\rightarrow$ `src/assets/codecs/GeometryAnimCodecs.cpp` (`.meshb`, `.skelb`, `.animb`).
   - **`F8-01b` Grupo B (Escena/Materiales/PSY/Prefabs):** `include/assets/codecs/SceneMaterialPsyCodecs.h` $\rightarrow$ `src/assets/codecs/SceneMaterialPsyCodecs.cpp` (`.matb`, `.psyb`, `.sceneb` + `CSceneBinaryLoaderHook`, `.prefabb`).
   - **`F8-01b` Grupo C (UI/Audio/Config):** `include/assets/codecs/UiAudioConfigCodecs.h` $\rightarrow$ `src/assets/codecs/UiAudioConfigCodecs.cpp` (`.fontb`, `.audiob`, `game.bin`, `.inputb`).
   - **`F8-02a` (Núcleo `engine_cooker` CLI + Caché Incremental):** `include/cooker/{CookerTypes,CookCacheManifest,IAssetCooker,CookerPipeline}.h` $\rightarrow$ `src/cooker/{CookerTypes,CookCacheManifest,GenericAssetCookers,CookerPipeline,CookerMain}.cpp`.
3. **Oleada 2 en paralelo (2 `git worktree` disjuntos):**
   - **`F8-02b` (Targets de Plataforma):** `include/assets/codecs/PlatformBinaryCodecs.h` + `include/cooker/targets/OpenPlatformTargets.h` $\rightarrow$ `src/assets/codecs/PlatformBinaryCodecs.cpp` y `src/cooker/targets/OpenPlatformTargets.cpp` (`pc-vulkan`, `android-vulkan`, `quest-vulkan`, `ios-metal`).
   - **`F8-03a` (`.pak`, `CVirtualFileSystem` y `ma_vfs`):** `include/vfs/{IVfsMountBackend,PakFormat,VirtualFileSystem,MiniaudioVfsBridge}.h` $\rightarrow$ `src/vfs/*.cpp` (+ conexión de `ResolvePath` en `src/assets/AssetManager.cpp`).
4. **Cierre secuencial en `main` (`F8-03b`):**
   - `include/game/ShippingBootstrap.h` $\rightarrow$ `src/game/ShippingBootstrap.cpp`, preset CMake `shipping` y validación *end-to-end* de `games/template_game` arrancando exclusivamente desde `.pak`.

---

## 2. Contenedor Binario Estándar y Registro de Codecs (`F8-01a`)
- **Endianness y Determinismo:** Formato *wire* canónico **Little-Endian** en todas las arquitecturas soportadas (x86_64/ARM64 en PC, consolas, Meta Quest/XR, Android e iOS). Todo *padding* de alineación se rellena determinísticamente con bytes `0x00` (`CBinaryWriter::AlignTo`), garantizando salidas reproducibles bit a bit e invariancia de hashes en CI.
- **Layout `AssetBinaryHeader` (`64 bytes` exactos = 1 línea de caché, `alignas(16)`, POD):**
  - `[0..3]` `m_uMagic` (`'EV4B'`, `0x42345645`), `[4..5]` `m_uContainerVersion` (`1`), `[6..7]` `m_ePlatformTag` (`EPlatformTag : uint16_t`).
  - `[8..11]` `m_uAssetTypeId` (`BinaryAssetTypeId`: FourCC persistente como `'MSHB'` o hash FNV-1a32 con bit 31 activo para tipos custom de juego, independiente del orden estático de `AssetType<T>::Id()`).
  - `[12..15]` `m_uSchemaVersion`, `[16..19]` `m_uAlignment` (potencia de 2: `16`, `32`, `64`, `4096`), `[20..21]` `m_uFlags` (`EBinaryContainerFlags`), `[22..23]` `m_uChunkCount`.
  - `[24..31]` `m_uChunkTableOffset`, `[32..39]` `m_uPayloadOffset` (alineado a `m_uAlignment`), `[40..47]` `m_uPayloadSize`, `[48..55]` `m_uXXHash64` (calculado sobre todos los bytes `[64 .. m_uPayloadOffset + m_uPayloadSize)` cubriendo tabla de *chunks*, *padding* y *payload*), `[56..63]` `m_uSourceAssetId`.
- **`EPlatformTag` Extensible:** `Generic (0)`, `PC_Vulkan (1)`, `iOS_Metal (2)`, `Android_Vulkan (3)`, `Quest_Vulkan (4)`, `MacOS_Metal (5)`, ranuras reservadas para perfiles de consola sin exponer SDKs bajo NDA en cabeceras públicas (`Console_Profile0..7 = 0x0100..0x0107`) y `CustomTargetBase = 0x1000`.
- **Tabla Opcional de Chunks (`AssetBinaryChunkEntry`, `32 bytes` exactos, `alignas(8)`, POD):**
  - `char m_acName[12]` (ej. `"META"`, `"VERT"`, `"SKIN"`, `"LUTS"`, `"EXPR"`, `"DATA"`), `uint32_t m_uChunkVersion`, `uint64_t m_uOffset` (relativo a `m_uPayloadOffset`) y `uint64_t m_uSize`.
  - `CBinaryReader::OpenChunkReader` crea sub-lectores acotados estrictamente a `[offset, offset + size)` para impedir *overruns* y permitir añadir nuevos *chunks* opcionales sin romper lectores previos.
- **Ownership de Memoria Alineada (`CAlignedByteBuffer`) y Validación (`CAssetCodecRegistry`):**
  - `CAlignedByteBuffer` gestiona bloques RAII *move-only* mediante `::operator new(size, std::align_val_t)` (16/32/64/4096 B) reutilizables sin reasignación, garantizando lecturas *zero-copy* (`ReadAlignedSpan<TPod>`) seguras bajo ASan/UBSan.
  - `CAssetCodecRegistry` valida `Magic`, `ContainerVersion`, `BinaryAssetTypeId`, compatibilidad de `EPlatformTag`, ventana `[m_uMinSchemaVersion .. m_uCurrentSchemaVersion]`, alineación y `XXHash64` antes de invocar `DecodeRawPayload`, rechazando corrupciones o esquemas obsoletos/futuros con códigos explícitos `EBinaryError` (cero excepciones).

---

## 3. Codecs Binarios Genéricos (`PlatformTag::Generic`, `F8-01b`)
- **Grupo A (`GeometryAnimCodecs.h`):**
  - `.meshb` (`'MSHB'`): `META` (bounds + contadores), `VERT` (`MeshVertex` 16B aligned), `SKIN` opcional (`MeshSkinData` `alignas(16)`), `INDX` (`uint32_t`) y `SUBM` (`MeshSubmesh`).
  - `.skelb` (`'SKLB'`): `META`, `NAME`, `PARN`, `BIND` (`JointTransform` `alignas(16)`), `IBMS` (`Mat4` 16B aligned) y `TOPO` (orden topológico precalculado).
  - `.animb` (`'ANMB'`): `META` + `CHAN` (canales TRS con `EAnimationInterpolation`, tiempos y claves contiguas).
- **Grupo B (`SceneMaterialPsyCodecs.h`):**
  - `.matb` (`'MATB'`): factores PBR Metallic-Roughness, `EMaterialAlphaMode` y los 5 `MaterialTextureSlot` (ruta normalizada + `AssetID`).
  - `.psyb` (`'PSYB'`, alineado a `64B` SIMD): serializa canales custom, tablas flotantes pre-horneadas de `CCurveLut` y `CColorGradientLut` HDR lineal, programas compilados `ExpressionBytecode` VM, polígonos `SPsyCutoutPolygon` precalculados y *sub-emitters*, reconstruyendo `m_vctCompiledPayloads` en carga sin compilador de texto, sin JSON y sin `stb_image`.
  - `.prefabb` (`'PFBB'`) y `.sceneb` (`'SCNB'`): nodos jerárquicos topológicos (`parentIndex < nodeIndex`) cubriendo todos los componentes ECS de Fases 1–7, descripciones físicas + cascos convexos, *blackboard* VFX y blobs POD custom reflejados con remapeo de `Entity`. `CSceneBinaryLoaderHook` conecta `.sceneb` directamente a `game::CSceneManager`.
- **Grupo C (`UiAudioConfigCodecs.h`):**
  - `.fontb` (`'FNTB'`): metadatos SDF/MSDF, referencia al atlas Bindless, tablas ordenadas de `SUiGlyphMetrics` y `SUiKerningPair` (regenerando la LUT ASCII $O(1)$ al decodificar).
  - `.audiob` (`'AUDB'`): chunk `META` (`SAudioBinaryMeta`) + chunk `DATA` alineado a 16B; expone `InspectAudioDataRange` para que pistas largas hagan *streaming* del sub-rango `DATA` vía VFS sin cargar el archivo completo en RAM.
  - `game.bin` (`'GMFB'`) y `.inputb` (`'INPB'`): `SGameManifest` y acciones/contextos/`SActionBinding` de fábrica sin parser JSON.
- **Resolución Canónica en `CAssetManager`:** `ASSETS_BIND_COOKED_EXTENSION(TAsset, ".extb")` permite que `CAssetManager` (`SetPreferCookedAssets(true)`) redirija rutas lógicas (`"chars/hero.glb"` pedido como `MeshAsset`, `SkeletonAsset` o `AnimationClip`, o `"tex/a.png"` como `TextureAsset`) hacia `.meshb`, `.skelb`, `.animb` o `.texb` sin `#ifdef` en el código de juego.

---

## 4. `engine_cooker` Incremental y Targets por Plataforma (`F8-02a` / `F8-02b`)
- **Separación Estricta de Salidas y Caché (`CCookerPipeline`, `CCookCacheManifest`):**
  - `cooked/generic/`: assets `EPlatformTag::Generic` compartidos entre todas las plataformas (aplicando `OptimizeMeshVertexCache` tipo Forsyth sobre mallas y pre-horneado completo de `.psyb` y `.fontb`).
  - `cooked/<target>/`: assets específicos de plataforma (`.texb` y `.shdb` etiquetados con el `EPlatformTag` del target).
  - `cooked/cook_cache.bin`: invalida selectivamente solo las entradas cuyo `SourceContentXXHash64`, dependencias transitivas (`SCookDependencyRecord`), `SchemaVersion` del tipo concreto, `kCookerToolVersion` o `TargetOptionsHash` hayan cambiado.
- **Extensibilidad y Targets Abiertos (`IPlatformCookerTarget`, `OpenPlatformTargets.h`, `PlatformBinaryCodecs.h`):**
  - `IPlatformCookerTarget` permite registrar plugins externos o SDKs propietarios de consola sin tocar `CCookerPipeline`.
  - Targets incluidos: `pc-vulkan` (texturas/atlas SDF mipmapped en **BC7** + GLSL $\rightarrow$ **SPIR-V**), `android-vulkan` y `quest-vulkan` (texturas/atlas SDF mipmapped en **ASTC** + GLSL $\rightarrow$ **SPIR-V**), e `ios-metal` (texturas/atlas SDF mipmapped en **ASTC** en cualquier host + MSL $\rightarrow$ **`.metallib`** en macOS/CI, con *fallback* determinista `EShaderBinaryEncoding::MslSourceFallback` al cocinar desde Windows/Linux).

---

## 5. Formato `.pak`, `CVirtualFileSystem`, `ma_vfs` y Build `shipping` (`F8-03a` / `F8-03b`)
- **Layout Binario `.pak` (`PakFormat.h`, Little-Endian):**
  - `PakHeader` (`64 bytes`, `alignas(16)`, `'EPAK'` v1): `m_ePlatformTag`, `m_uBlockSize` (64 KB por defecto), offsets a TOC, tabla de bloques y tabla opcional de rutas debug, protegidos por `m_uIndexXXHash64`.
  - `PakTocEntry` (`48 bytes`, `alignas(8)`): ordenado estrictamente por `m_uPathHash64` (FNV-1a 64 bits de ruta normalizada) para búsqueda binaria $O(\log N)$ *lock-free* con verificación estricta anti-colisiones al empaquetar (`cooked/<target>/` prevalece sobre `cooked/generic/` ante clave idéntica). Soporta alineación por potencia de 2 (`1u << m_uAlignmentLog2`) y `EPakCompression` (`None`, `LZ4`, `Zstd`).
  - `PakBlockEntry` (`16 bytes`, `alignas(8)`): indexa bloques independientes de 64 KB permitiendo `ReadEntrySlice` / `Seek` aleatorio para *streaming* sin descomprimir archivos completos; pistas `.audiob` en *streaming* se almacenan sin recomprimir (`EPakCompression::None`) para *seek* instantáneo.
- **Montajes Multiplataforma y Concurrencia (`CVirtualFileSystem`, `MiniaudioVfsBridge.h`):**
  - `IVfsMountBackend` abstrae directorios sueltos OS con *timestamps* de Hot-Reload (`CStdFilesystemMountBackend`), bundle de iOS (`CIosBundleMountBackend`), `AAssetManager*`/OBB de Android y Meta Quest (`CAndroidAssetMountBackend`, opaco vía `void*`) y archivos `.pak` (`CPakMountBackend`).
  - Cada `IVfsReadStream` abierto o clonado mantiene su propio cursor independiente (incluyendo `CVfsSubRangeStream` sobre el chunk `DATA` de `.audiob`), permitiendo lecturas concurrentes sin contención desde workers de `CAssetManager::LoadAsync` y desde el hilo de audio de `miniaudio` (`CVfsAudioStreamResolver` + `CMiniaudioVfsAdapter` `ma_vfs`).
- **Guards del Preset `shipping` (`include/core/config/ShippingConfig.h` + `ShippingBootstrap.h`):**
  - Con `ENGINE_SHIPPING_BUILD=1`, quedan desactivados en tiempo de compilación `ENGINE_ENABLE_EDITOR=0`, `ENGINE_ENABLE_IMGUI=0`, `ENGINE_ENABLE_PIE=0`, `ENGINE_ENABLE_HOT_RELOAD=0`, `ENGINE_ENABLE_DEBUG_RENDERER=0` y `ENGINE_ENABLE_SOURCE_ASSET_IMPORTERS=0`, activando `ENGINE_ENABLE_PAK_ONLY_BOOT=1`.
  - `ENGINE_ENABLE_USER_SETTINGS_JSON=1` permanece siempre activo exclusivamente para `input::CUserSettingsStorage` (`user_settings.json` en almacenamiento escribible de usuario).
