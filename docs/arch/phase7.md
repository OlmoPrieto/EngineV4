# Fase 7 — Capa de Aplicación de Juego y Runtime de Producción

## Convivencia con Headers Legacy y Aislamiento por Oleadas (`git worktree`)
- **Convivencia limpia sin colisiones de símbolos ni rotura de código previo:**
  - Los headers heredados del prototipo 2D en el namespace global (`include/input/input_manager.h`, `include/ui/UI.h` e `include/game/{game,game_manager,scene,game_scene,inventory_scene,potions_scene,network_protocol}.h`) **permanecen intactos** para no romper targets ni tests existentes (`GEMINI.md` §2).
  - Todos los contratos nuevos de Fase 7 utilizan nombres de archivo `UpperCamelCase.h` y viven encapsulados bajo namespaces propios del motor (`namespace input`, `namespace audio`, `namespace scene`, `namespace editor`, `namespace ui`, `namespace game`), eliminando cualquier colisión con `CInputManager`, `CButton`, `CGame` o `CScene`.
  - Las extensiones sobre headers compartidos de fases previas (`SceneHandles.h`, `AssetTypes.h`, `AssetManager.h`, `AudioComponents.h` e `IAudioBackend.h`) quedan cerradas por adelantado de forma 100% retrocompatible:
    - `scene::AudioSource` reutiliza sus 5 bytes de *padding* final (`offsets 35..39`) para `m_uBus`, `m_uAttenuationModel`, `m_bStreaming`, `m_bPersistentAcrossScenes` y `m_bEnableHrtf`, manteniendo intacto `sizeof(AudioSource) == 40` y `alignof(AudioSource) == 8`.
    - Los nuevos métodos virtuales de `audio::IAudioBackend` (`Suspend`, `Resume`, buses, `StopLevelSources`, atenuación/pan) proveen implementaciones *inline* por defecto para que `CNullAudioBackend` siga compilando sin cambios en todos los worktrees.
- **Plan de aislamiento en 3 oleadas paralelas sin conflictos de merge:**
  - **Oleada 1 (directorios `.cpp` 100% disjuntos):**
    - `F7-01`: `include/input/{InputTypes,InputSystem,UserSettingsStorage}.h` $\rightarrow$ `src/input/`.
    - `F7-02`: `include/audio/{AudioTypes,IAudioBackend,MiniaudioBackend,AudioEcsSystem}.h` + `include/scene/AudioComponents.h` $\rightarrow$ `src/audio/`.
    - `F7-04a`: `include/ui/{UiTypes,UiFontAsset,UiLayout,UiRenderPass}.h` $\rightarrow$ `src/ui/` (`UiFontAsset.cpp`, `UiLayout.cpp`, `UiRenderPass.cpp`) + shaders UI.
  - **Oleada 2 (directorios `.cpp` disjuntos):**
    - `F7-03`: `include/scene/PrefabAsset.h` + `include/editor/PieSession.h` $\rightarrow$ `src/scene/PrefabAsset.cpp` y `src/editor/PieSession.cpp`.
    - `F7-04b`: `include/ui/UiNavigation.h` $\rightarrow$ `src/ui/UiNavigation.cpp`.
  - **Oleada 3 (integración de runtime y proyecto plantilla):**
    - `F7-05`: `include/game/{GameManifest,GameStateMachine,SceneManager,IGameApp}.h` + multi-raíz en `include/assets/AssetManager.h` $\rightarrow$ `src/game/`, `src/assets/AssetManager.cpp` y `games/template_game/`.

## Input System por Acciones y Perfil de Usuario (`input`, `F7-01`)
- **Identificadores y layouts alineados sin RTTI (`InputTypes.h`):**
  - `ActionId` y `ContextId` (`uint64_t`): hashes deterministas FNV-1a `constexpr` (`HashActionName`, `HashContextName`, remapeando `0 -> 1`) para consultas $O(1)$ sin asignaciones dinámicas por frame.
  - `SInputPose6DoF` (`64 bytes` = 1 línea de caché exacta, `alignas(16)`, trivialmente copiable): orientación `Quat`, posición `Vec3`, velocidades lineal/angular `Vec3`, flags de tracking y `EXrPoseSlot` en coordenadas Right-Handed Y-Up (`+X` derecha, `+Y` arriba, `-Z` adelante).
  - `ISixDofPoseProvider`: punto de extensión sin RTTI para enchufar OpenXR / Meta Quest o sensores IMU móviles sin acoplar SDKs propietarios a `engine_core`.
  - `SInputEvent` (`96 bytes`, `alignas(16)`, POD): cola plana de eventos crudos sintéticos o de plataforma (teclado, ratón, hasta `kMaxGamepads = 4` mandos, `kMaxTouchPoints = 10` contactos multitáctiles, poses 6DoF y cambio de foco).
- **Pila de contextos, consumo e inyección virtual (`CInputSystem`, `InputSystem.h`):**
  - Soporta contextos apilables (`Editor`, `Gameplay`, `Menu`, `Paused` y contextos custom) evaluados de mayor a menor prioridad / tope de pila. Los controles físicos consumidos (`m_bConsumeInput == true`) o bloqueados (`m_bBlocksLowerContexts == true`) quedan enmascarados para capas inferiores.
  - **Garantía de cero estados atascados:** al hacer `PopContext`, activar un contexto bloqueante o recibir `OnFocusChanged(false)`, todas las acciones activas afectadas emiten transición limpia de liberación/cancelación (`Canceled` / `ReleasedThisFrame`) y limpian el estado físico retenido.
  - **Inyección de acciones virtuales por frame (`InjectVirtualDigital`, `InjectVirtualAxis1D`, `InjectVirtualAxis2D`, `InjectVirtualPose6DoF`):** buffer transitorio preasignado que expira automáticamente al cierre de cada `Update()`, permitiendo que joysticks y botones táctiles de `F7-04b` alimenten `"Move"`, `"Look"`, `"Fire"` o `"Jump"` sin acoplar `input` a `ui`.
- **Persistencia no destructiva (`CUserSettingsStorage`, `UserSettingsStorage.h`):**
  - Abstrae la ruta escribible por usuario mediante `IPlatformUserPathProvider` (PC, Android `internalDataPath`, iOS `Application Support`, Meta Quest y consolas, más directorio override para tests headless).
  - Almacena secciones versionadas independientes (`SUserSettingsSection`: nombre, `m_uVersion` y objeto JSON crudo sin exponer `nlohmann::json` en `.h`). Actualizar o restaurar a fábrica la sección `"input"` preserva intactas cualesquiera secciones ajenas (`"graphics"`, `"audio"`, etc.) y es compatible con builds `shipping` (`F8-03b`).

## Audio Espacial 3D (`miniaudio`) y Sincronización ECS (`audio`, `F7-02`)
- **Aislamiento estricto de `miniaudio` y buses (`AudioTypes.h`, `MiniaudioBackend.h`):**
  - `CMiniaudioBackend` encapsula `miniaudio.h` exclusivamente en `src/audio/MiniaudioBackend.cpp` mediante `std::unique_ptr<SImpl>` (compatible con `-fno-exceptions` y `-fno-rtti`), gestionando voces activas en un `core::containers::CResourcePool` indexado por `scene::AudioSourceHandle` generacional.
  - Árbol de mezcla de 5 buses (`EAudioBus`: `Master` $\leftarrow$ `{ SFX, Music, UI, Voice }`) con ganancia y `mute` independientes.
  - Soporta modo headless determinista (`m_bUseNullDevice = true` + `PumpNullDeviceFrames`) para validación CI y ASan sin hardware físico.
  - **Streaming preparado para VFS (`IAudioDataSource` + `IAudioStreamResolver`):** desacopla la lectura/seek y clonado de cursores respecto a `std::filesystem`, dejando el punto exacto de montaje para `CVirtualFileSystem` / `.pak` (`ma_vfs`) en `F8-03a`.
  - **Ciclo `Suspend()` / `Resume()`:** detiene y reanuda limpiamente el dispositivo de audio ante paso a segundo plano o interrupciones del sistema en iOS, Android, Meta Quest y consolas sin invalidar handles ni perder cursores de reproducción.
- **Sincronización ECS, atenuación 3D y limpieza de voces (`CAudioEcsSystem`, `AudioEcsSystem.h`):**
  - Sincroniza `scene::AudioListener` y `scene::AudioSource` con `scene::Transform` en Right-Handed Y-Up, evaluando atenuación por distancia (`EvaluateSpatialVoice3D`), *panning* estéreo y el hook opcional `ISpatializerExtension` para audio binaural/HRTF en XR.
  - Mantiene un registro interno `Entity -> AudioSourceHandle` que detecta en $O(1)$ entidades destruidas en `ecs::CRegistry` y libera sus voces de inmediato (cero fugas), además de `StopAllLevelVoices()` para detener voces de nivel (`!m_bPersistentAcrossScenes`) en PIE Stop y cambios de escena.

## Sistema de Prefabs (`.prefab`) y Play-In-Editor (`scene` + `editor`, `F7-03`)
- **`CPrefabAsset` y `CPrefabLoader` (`include/scene/PrefabAsset.h`):**
  - Vinculado a `scene::PrefabHandle` (`ASSETS_BIND_HANDLE_TAG(scene::CPrefabAsset, scene::PrefabTag)`). Pre-decodifica sub-jerarquías ordenadas topológicamente (`m_iParentNodeIndex < nodeIndex`) para instanciación en runtime con **cero parseo JSON**.
  - Cubre todos los subsistemas activos: `SEntityName`, `Transform`, `MeshRenderer`, `SkinnedMeshRenderer`, `Light`, `RigidBody` (+ `physics::SPhysicsBodyDesc` y cascos convexos), `ParticleEmitter`, `psy::ParticleSystemComponent` (+ `CVfxBlackboard`), `AudioSource`, `AudioListener` y blobs de componentes POD custom reflejados con tabla `SPrefabEntityFieldRemap` para remapeo automático de referencias intra-prefab.
  - Ofrece instanciación inmediata (`SpawnImmediate`) e instanciación diferida segura en mitad de frame/workers vía `ecs::CCommandBuffer` (`SpawnDeferred` + `FinalizeDeferredSpawn` tras `Flush()`).
- **Sesión Play-In-Editor y hook desacoplado (`CPieSession` e `IPieGameHook`, `include/editor/PieSession.h`):**
  - `StartPlay()` serializa un *snapshot* en memoria del `ecs::CRegistry` de edición, conmuta `CInputSystem` de `Editor` a `Gameplay` e invoca `IPieGameHook::OnPieStart()`.
  - `StopPlay()` ejecuta `OnPieStop()`, detiene todas las voces de simulación, limpia instancias de partículas y cuerpos físicos de simulación, restaura el contexto `Editor` con `ResetAllPhysicalStates()` y reconstruye el estado exacto previo del `CRegistry`.
  - `InstantiatePrefabFromViewportDrop()` resuelve el rayo del viewport contra geometría o el plano $Y = 0$ para arrastrar `.prefab` directamente a la escena.

## UI In-Game Minimalista DOD y Navegación Multimodal (`ui`, `F7-04`)
- **Independencia total de Dear ImGui y compatibilidad con `shipping` (`UiTypes.h`, `UiFontAsset.h`, `UiLayout.h`, `UiRenderPass.h`):**
  - **Tipografía SDF/MSDF pregenerada (`CUiFontAsset` / `CUiFontLoader`, `scene::UiFontHandle`):** carga métricas + atlas Bindless desde `CAssetManager` (compatible con `msdf-atlas-gen` y esquema `.font` v1, sin rasterización TTF en runtime, listo para `.fontb` en `F8-01b`) con LUT ASCII $O(1)$, búsqueda binaria Unicode $O(\log N)$ y fuente SDF procedural de respaldo en memoria.
  - **Layout ligero DOD (`CUiLayoutContext`):** resuelve *Safe Area insets* (notch/bordes en iOS/Android + *TV overscan* en consolas), *anchors*, márgenes y contenedores lineales H/V sobre pilas fijas en L1 (`kMaxUiContainerDepth = 16`) con cero asignaciones por frame.
  - **Vertex Pulling unificado 2D Screen-Space y 3D World-Space (`CUiRenderPass`):**
    - `SGpuUiQuad` ocupa exactamente **`64 bytes` (`1 línea de caché`, `alignas(16)`)** en ring-buffer SSBO (`slot 0`, `vertexStride = 0`, 6 vértices por quad) y `SGpuUiPushConstants` ocupa **`80 bytes` (`alignas(16)`)** (< límite mínimo de 128 B en Vulkan).
    - Precalienta 4 PSOs en `Initialize()` (Screen-Space sin depth y World-Space 3D con test Reverse-Z `CompareOp::GreaterOrEqual` y `DepthWrite = false`) para renderizar tanto HUD 2D al final de `CRenderGraph` como menús 3D diegéticos/XR sobre `SUiWorldCanvasDesc` en Vulkan y Metal.
- **Navegación multimodal y controles táctiles virtuales (`CUiNavigator`, `UiNavigation.h`):**
  - Unifica ratón, teclado/gamepad (conectado al contexto `Menu` de `CInputSystem` con *scoring* direccional geométrico + vecinos explícitos), multitáctil móvil por `touchId` independiente y puntero raycast 3D (`IntersectRayWithWorldCanvas` para mandos Meta Quest/XR).
  - Expone `VirtualJoystick2D` y `VirtualActionButton`, que rastrean dedos simultáneos por `touchId` e inyectan ejes/botones virtuales directamente hacia `CInputSystem` (`F7-01a`).

## Arquitectura de Aplicación (`IGameApp`), `game.json` y `CSceneManager` (`game` + `assets`, `F7-05`)
- **Multi-raíz en `CAssetManager` (`include/assets/AssetManager.h`):**
  - `AddSearchRoot`, `RemoveSearchRoot`, `ClearSearchRoots` y `GetSearchRoots` permiten montar simultáneamente assets base del motor y assets específicos de `games/<juego>/` con prioridad determinista como puente limpio hacia `CVirtualFileSystem` (`F8-03a`).
- **Manifiesto `game.json` y Máquina de Estados (`GameManifest.h`, `GameStateMachine.h`):**
  - `SGameManifest` y `CGameManifestLoader` definen escena de arranque (`bootScene`), catálogo de escenas por ID con lista de precarga, ruta de *bindings* por defecto, configuración de ventana/VSync/preset gráfico, raíces de assets y `saveDataVersion`.
  - `CGameStateMachine` gestiona transiciones diferidas atómicas (`Menu`, `Loading`, `Gameplay`, `Paused`, `GameOver` y estados custom, soportando estados *overlay* como `Paused` sobre `Gameplay`), sincroniza contextos en `CInputSystem` y aloja `CPersistentGameStore` (blackboard clave-valor persistente entre escenas e independiente del `ecs::CRegistry` de nivel).
- **Gestor de Escenas determinista (`CSceneManager`, `SceneManager.h`):**
  - `UnloadActiveScene()` limpia en orden estricto de dependencias: voces de audio de nivel $\rightarrow$ instancias de partículas PSY $\rightarrow$ cuerpos rígidos/BVH en `CPhysicsWorld` $\rightarrow$ `CCommandBuffer` y `ecs::CRegistry`, garantizando 0 residuos tras cambios consecutivos de escena.
  - Abstrae la resolución de `.scene` mediante `ISceneBinaryLoaderHook` (`MakeCookedSceneVirtualPath` $\rightarrow$ `.sceneb`) para que `F8-01b` active escenas binarias cocinadas sin tocar código de juego, e integra precarga asíncrona sobre `CAssetManager::LoadAsync` + pantalla de carga HUD.
- **Ciclo de vida multiplataforma y puente PIE (`IGameApp` y `CGameAppHost`, `IGameApp.h`):**
  - `IGameApp` cubre `OnInit`, `OnFixedUpdate`, `OnUpdate`, `OnRenderUI`, `OnSuspend`, `OnResume`, `OnFocusChanged`, `OnSurfaceLost`, `OnSurfaceRecreated` y `OnShutdown` (listo para PC, consolas, Meta Quest/OpenXR, Android `ANativeWindow` e iOS).
  - `CGameAppHost` implementa `editor::IPieGameHook`, ejecutando exactamente el mismo `IGameApp`, `CGameStateMachine`, `CSceneManager` y HUD `OnRenderUI` tanto en ejecutable standalone (`games/template_game/`) como dentro del viewport del editor en modo PIE.
