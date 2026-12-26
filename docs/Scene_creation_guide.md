# Guía de Creación de Escenas — EngineV4

Esta guía describe el flujo completo, archivo por archivo, para crear una escena jugable o interactiva dentro de **EngineV4** respetando su arquitectura **DOD (Data-Oriented Design)**, **ECS basado en Sparse Sets**, **Bindless RHI** y **Render Graph** (`C++20`, `-fno-exceptions`, `-fno-rtti`).

---

## 1. Convenciones Obligatorias del Motor

Antes de crear archivos, recuerda las invariantes globales definidas en `docs/ARCHITECTURE.md`:

- **Espacio y coordenadas:** Mano derecha (*Right-Handed*), Y-Up (`+X` derecha, `+Y` arriba, `-Z` forward), Reverse-Z (`D32_SFLOAT`, `near = 1.0f`, `far = 0.0f`).
- **Handles generacionales:** Nunca almacenes punteros crudos (`T*`) ni `std::shared_ptr` en componentes ECS. Usa siempre `ecs::Entity`, `scene::MeshHandle`, `scene::MaterialHandle`, `scene::TextureHandle`, etc.
- **Sin RTTI ni excepciones:** Todo componente que deba aparecer en el Inspector de ImGui o serializarse a JSON debe registrarse explícitamente con `ECS_FIELD(...)` (`include/ecs/ComponentReflection.h`).
- **Estilo de código:** 2 espacios de indentación, llaves en nueva línea, prefijo `C` para clases, `m_` para miembros (incluso en structs) y prefijos de tipo (`i`, `u`, `f`, `b`, `v3`, `q`, `m4`, `h`, `p`) donde aporten claridad.

---

## 2. Mapa de Archivos a Crear y Modificar

Para una escena nueva (por ejemplo, `MyScene`), este es el mapa exacto de ficheros implicados:

| Acción | Ruta del archivo | Responsabilidad |
| :--- | :--- | :--- |
| **Crear** | `assets/meshes/<modelo>.glb` (o `.fbx`/`.obj`) | Geometría 3D normalizada a Right-Handed Y-Up. |
| **Crear** | `assets/materials/<material>.mat` | Definición JSON v1 del material PBR + rutas de texturas. |
| **Crear** | `include/game/MySceneComponents.h` | Componentes POD propios de tu gameplay + registro de reflexión `ECS_FIELD`. |
| **Crear** | `include/game/MyMovementSystem.h` y `src/game/MyMovementSystem.cpp` | Sistemas DOD puros que operan sobre vistas `CRegistry::View<...>`. |
| **Crear** | `include/game/MyScene.h` y `src/game/MyScene.cpp` | Orquestador de la escena (`Initialize`, `Update`, `Render`, `Shutdown`). |
| **Modificar** | `src/main.cpp` | Añadir flag CLI (ej. `--demo-myscene`) y enganchar al bucle principal. |
| **Modificar** | `CMakeLists.txt` | Registrar los nuevos `.cpp` en el target correspondiente. |
| **Modificar** | `Win/EngineV4.vcxproj` | Registrar `<ClCompile>` y `<ClInclude>` para compilación con MSBuild en Windows. |
| **Revisar** | `Mac/build_mac.sh` | Añadir los `.cpp` nuevos solo si el script los lista manualmente. |

---

## 3. Paso 1: Preparar los Assets en Disco

### 3.1. Mallas y Texturas
- **Mallas:** Coloca tus modelos en formato `.glb`/`.gltf` (`CGltfMeshImporter`), `.fbx` (`CFbxMeshImporter`) o `.obj` (`CObjMeshImporter`). Los importadores normalizan automáticamente a `MeshAsset` (`MeshVertex` de 48 bytes, *winding* CCW, tangentes y `AABB` local).
- **Texturas:** Formatos soportados por `CTextureLoader` (`stb_image`): `.png`, `.jpg`, `.jpeg`, `.tga`, `.bmp`. El motor genera la cadena completa de mipmaps CPU hasta `1x1` respetando espacio `sRGB` (albedo/emissive) o `Linear` (metallic/roughness/normal).

### 3.2. Archivo de Material (`.mat`)
Crea un archivo JSON siguiendo el esquema v1 (`kMaterialSchemaVersion = 1`) en `assets/materials/player.mat`. Si omites cualquier textura, `CMaterialBindlessSystem` asignará automáticamente un fallback `1x1` (blanco o normal plano):

```json
{
  "version": 1,
  "albedoFactor": [0.85, 0.25, 0.20, 1.0],
  "metallicFactor": 0.1,
  "roughnessFactor": 0.6,
  "normalScale": 1.0,
  "emissiveFactor": [0.0, 0.0, 0.0],
  "alphaMode": "Opaque",
  "alphaCutoff": 0.5,
  "doubleSided": false,
  "textures": {
    "albedo": "assets/textures/player_albedo.png",
    "metallic": "",
    "roughness": "",
    "normal": "",
    "emissive": ""
  }
}
```

---

## 4. Paso 2: Definir Componentes y Reflexión (`include/game/MySceneComponents.h`)

El motor ya provee los 5 componentes base en `scene::RegisterSceneComponents(CRegistry&)`:
- `scene::Transform` (`192 bytes`, `alignas(16)`): TRS local, enlaces intrusivos padre/hijo, `m_uDirtyFlags` y matrices `m_m4LocalMatrix` / `m_m4WorldMatrix`.
- `scene::MeshRenderer` (`16 bytes`): `MeshHandle`, `MaterialHandle`, `m_uLayerMask`, flags de visibilidad/sombras.
- `scene::ParticleEmitter`, `scene::AudioSource` y `scene::AudioListener` (stubs preparados para fases futuras).

Para cualquier lógica propia (ej. un personaje controlable), crea componentes **POD planos** en `include/game/MySceneComponents.h` y regístralos para que el Inspector ImGui (`F2-03`) y el Serializador JSON (`F2-04`) los reconozcan:

```cpp
#pragma once

#include "ecs/ComponentReflection.h"
#include "ecs/Registry.h"

namespace game
{

struct SPlayerController
{
  float m_fMoveSpeed = 5.0f;
  float m_fTurnSpeed = 10.0f;
  bool m_bCanMove = true;
};

inline void RegisterMySceneComponents(ecs::CRegistry& rRegistry)
{
  // Registra SPlayerController con metadatos de reflexión sin RTTI
  static const ecs::FieldDescriptor aPlayerFields[] = {
    ECS_FIELD(SPlayerController, m_fMoveSpeed, ecs::EFieldType::Float),
    ECS_FIELD(SPlayerController, m_fTurnSpeed, ecs::EFieldType::Float),
    ECS_FIELD(SPlayerController, m_bCanMove, ecs::EFieldType::Bool),
  };

  rRegistry.RegisterComponent<SPlayerController>(
    "PlayerController",
    aPlayerFields,
    sizeof(aPlayerFields) / sizeof(aPlayerFields[0]));
}

} // namespace game
```

---

## 5. Paso 3: Implementar los Sistemas de Lógica (`include/game/MyMovementSystem.h` y `.cpp`)

Los sistemas son clases ligeras sin herencia ni estado pesado que iteran sobre vistas contiguas del `CRegistry`.

### `include/game/MyMovementSystem.h`
```cpp
#pragma once

namespace ecs { class CRegistry; }
namespace input { class CInputState; }

namespace game
{

class CMyMovementSystem
{
public:
  void Update(ecs::CRegistry& rRegistry, const input::CInputState& rInput, float fDeltaTime);
};

} // namespace game
```

### `src/game/MyMovementSystem.cpp`
Reglas críticas al modificar un `scene::Transform`:
1. Modifica `m_v3LocalPosition`, `m_qLocalRotation` o `m_v3LocalScale`.
2. **Activa siempre `scene::ETransformDirtyFlags::Local`** en `m_uDirtyFlags` para que `CTransformHierarchy::UpdateWorldTransforms` recalcule `m_m4LocalMatrix` y propague `m_m4WorldMatrix` a los hijos.
3. Si necesitas crear o destruir entidades durante la iteración, usa `ecs::CCommandBuffer` y haz `Flush()` al final de la fase (nunca modifiques la estructura del `CRegistry` mientras iteras una `View`).

```cpp
#include "game/MyMovementSystem.h"
#include "game/MySceneComponents.h"
#include "ecs/Registry.h"
#include "scene/Transform.h"
#include "core/math/Math.h"
#include <cmath>

namespace game
{

void CMyMovementSystem::Update(
  ecs::CRegistry& rRegistry,
  const input::CInputState& rInput,
  float fDeltaTime)
{
  // Leer ejes en espacio Right-Handed Y-Up (-Z = forward, +X = right)
  core::math::Vec3 v3Dir{0.0f, 0.0f, 0.0f};
  if (rInput.IsKeyDown(/* W */)) v3Dir.z -= 1.0f;
  if (rInput.IsKeyDown(/* S */)) v3Dir.z += 1.0f;
  if (rInput.IsKeyDown(/* A */)) v3Dir.x -= 1.0f;
  if (rInput.IsKeyDown(/* D */)) v3Dir.x += 1.0f;

  const float fLenSq = v3Dir.x * v3Dir.x + v3Dir.z * v3Dir.z;
  if (fLenSq <= 1e-6f)
  {
    return;
  }

  const float fInvLen = 1.0f / std::sqrt(fLenSq);
  v3Dir.x *= fInvLen;
  v3Dir.z *= fInvLen;

  for (auto [hEntity, rTransform, rController] :
       rRegistry.View<scene::Transform, SPlayerController>())
  {
    if (!rController.m_bCanMove)
    {
      continue;
    }

    rTransform.m_v3LocalPosition.x += v3Dir.x * rController.m_fMoveSpeed * fDeltaTime;
    rTransform.m_v3LocalPosition.z += v3Dir.z * rController.m_fMoveSpeed * fDeltaTime;

    // Orientar hacia la dirección de movimiento (yaw alrededor de +Y)
    const float fYaw = std::atan2(-v3Dir.x, -v3Dir.z);
    rTransform.m_qLocalRotation = core::math::Quat::FromAxisAngle({0.0f, 1.0f, 0.0f}, fYaw);

    // Obligatorio para propagación en CTransformHierarchy
    rTransform.m_uDirtyFlags |= static_cast<uint8_t>(scene::ETransformDirtyFlags::Local);
  }
}

} // namespace game
```

---

## 6. Paso 4: Crear la Clase de Escena (`include/game/MyScene.h` y `.cpp`)

La clase de escena es dueña de los subsistemas activos y coordina las 4 fases del ciclo de vida: `Initialize`, `Update`, `Render` y `Shutdown`.

### 6.1. `Initialize(IRenderDevice& rDevice)` — Orden obligatorio
1. **Registrar componentes en el ECS:**
   - `scene::RegisterSceneComponents(m_oRegistry);`
   - `game::RegisterMySceneComponents(m_oRegistry);`
   - *(Opcional)* `m_oTransformHierarchy.Reserve(1024);` para evitar asignaciones por frame.
2. **Registrar loaders en `CAssetManager`:**
   - Registra `CGltfMeshImporter` (`.gltf`, `.glb`), `CFbxMeshImporter` (`.fbx`), `CObjMeshImporter` (`.obj`), `CMaterialLoader` (`.mat`) y `CTextureLoader` (`.png`, `.jpg`, `.jpeg`, `.tga`, `.bmp`).
3. **Cargar assets y subir a GPU:**
   - Carga mallas con `m_oAssetManager.Load<assets::MeshAsset>("assets/meshes/player.glb")` → `scene::MeshHandle`.
   - Carga materiales con `m_oAssetManager.Load<assets::MaterialAsset>("assets/materials/player.mat")` → `scene::MaterialHandle`.
   - Resuelve el material en `m_oMaterialBindlessSystem` para subir texturas con mipmaps, asignar índices Bindless y generar `SGpuMaterialData` (`80 bytes`).
   - Sube los Vertex/Index buffers de `MeshAsset` al `IRenderDevice`.
4. **Instanciar entidades en `m_oRegistry`:**
   - Crea la entidad (`m_hPlayer = m_oRegistry.CreateEntity()`).
   - Añade `scene::Transform`, `scene::MeshRenderer` (asignando `MeshHandle` y `MaterialHandle`) y `SPlayerController`.
   - Si hay jerarquía padre-hijo (ej. cámara o arma colgada del personaje), enlázala con `m_oTransformHierarchy.SetParent(m_oRegistry, hChild, m_hPlayer)`.
5. **Inicializar render/editor:**
   - Inicializa `m_oViewport.Initialize(rDevice, ...)` si vas a renderizar dentro de ImGui.

### 6.2. `Update(const input::CInputState& rInput, float fDeltaTime)` — Orden por frame
1. Ejecuta tus sistemas de gameplay: `m_oMovementSystem.Update(m_oRegistry, rInput, fDeltaTime);`.
2. Si hubo cambios estructurales encolados, ejecuta `m_oCommandBuffer.Flush(m_oRegistry);`.
3. **Propaga la jerarquía de transforms:** `m_oTransformHierarchy.UpdateWorldTransforms(m_oRegistry);`.
4. Actualiza la cámara (ej. siguiendo `m_oRegistry.TryGet<scene::Transform>(m_hPlayer)->WorldPosition()`).

### 6.3. `Render(IRenderDevice& rDevice, render::CRenderGraph& rGraph)` — Orden por frame
1. **Aplicar resizes pendientes del viewport antes del grafo:**
   - `m_oViewport.BeginFrame(rDevice);`
2. **Resetear el Render Graph:**
   - `rGraph.Reset();`
3. **Añadir el pase 3D offscreen:**
   - `m_oViewport.AddToRenderGraph(rGraph, [&](const render::CViewport::SPassInfo& rPass) { ... });`
   - Dentro de la lambda:
     - Actualiza el *aspect ratio* de la cámara con `rPass.m_fAspect`.
     - Recorre `m_oRegistry.View<scene::Transform, scene::MeshRenderer>()`.
     - Si `rMeshRenderer.m_bVisible` es `true`, sube `rTransform.m_m4WorldMatrix` vía `rDevice.RingAllocate(...)`, enlaza el `SGpuMaterialData` y emite el *draw call*.
4. **Añadir el pase de ImGui (si está activo):**
   - `m_oImGuiPass.AddToRenderGraph(rGraph, ...)` declarando `Read` sobre el color del viewport para que el grafo genere las barreras automáticamente.
   - Dibuja la ventana `"Viewport"` con `ImGui::Image(m_oViewport.GetUiTextureId(rDevice), ...)` y los paneles de Jerarquía e Inspector (`F2-03a`).
5. **Compilar y ejecutar:**
   - `rGraph.Compile();`
   - `rGraph.Execute(rDevice);`

### 6.4. `Shutdown(IRenderDevice& rDevice)` — Limpieza segura
1. Llama a `m_oViewport.Shutdown(rDevice)` y libera buffers/recursos GPU de la escena.
2. Descarga assets con `m_oAssetManager.UnloadAll()`.
3. **Importante:** `Shutdown` debe ejecutarse **antes** de destruir `IRenderDevice`, para que la cola `DeferredDelete` (`kMaxFramesInFlight = 2`) drene los recursos en `WaitIdle()` sin disparar *Validation Layers*.

---

## 7. Paso 5: Enganchar la Escena en `src/main.cpp`

En `src/main.cpp`, añade un flag CLI nuevo junto a los existentes (`--demo-cube`, `--demo-material`, `--demo-imgui`):

1. **Parseo de argumentos:** detecta `--demo-myscene`.
2. **Inicialización:** tras crear `IRenderDevice`, instancia `game::CMyScene oScene` y llama a `oScene.Initialize(rDevice)`.
3. **Bucle principal:**
   ```cpp
   while (!bShouldClose)
   {
     oInput.PollEvents();
     oScene.Update(oInput, fDeltaTime);

     rDevice.BeginFrame();
     oScene.Render(rDevice, oRenderGraph);
     rDevice.EndFrame();
   }
   ```
4. **Cierre:** llama a `oScene.Shutdown(rDevice)` antes de cerrar el dispositivo gráfico.

---

## 8. Paso 6: Registrar los Archivos en el Build

Para mantener compatibilidad multiplataforma (macOS/Clang + Windows/MSBuild + CMake):

1. **`CMakeLists.txt`:** añade `src/game/MyMovementSystem.cpp` y `src/game/MyScene.cpp` a la lista de fuentes del ejecutable/librería correspondiente.
2. **`Win/EngineV4.vcxproj`:** añade las entradas `<ClInclude Include="..\include\game\..." />` y `<ClCompile Include="..\src\game\..." />` para evitar errores de enlazado en MSBuild.
3. **`Mac/build_mac.sh`:** si el script lista archivos `.cpp` explícitamente, añade los dos nuevos.
4. **Verificación:** compila con `cmake --build --preset debug` (o `bash Mac/build_mac.sh` en macOS) y ejecuta `ctest --preset debug --output-on-failure`.

---

## 9. Checklist Rápida de Errores Comunes

- **El personaje se mueve en memoria pero no en pantalla:** olvidaste activar `rTransform.m_uDirtyFlags |= static_cast<uint8_t>(scene::ETransformDirtyFlags::Local)` o no estás llamando a `CTransformHierarchy::UpdateWorldTransforms(m_oRegistry)` antes de `Render()`.
- **El componente no aparece en el Inspector de ImGui:** faltó llamar a `RegisterMySceneComponents(m_oRegistry)` en `Initialize()`.
- **Warnings de Vulkan Validation Layers al cerrar:** estás destruyendo `IRenderDevice` antes de llamar a `oScene.Shutdown(rDevice)`.
- **Malla invisible o al revés:** revisa que la cámara use `PerspectiveReverseZ` (Right-Handed Y-Up) y que el personaje esté delante de la cámara en `-Z` (o dentro del rango `[near, far]`).
- **Compila en Mac pero falla al volver a Windows:** faltó añadir los nuevos `.cpp`/`.h` en `Win/EngineV4.vcxproj`.