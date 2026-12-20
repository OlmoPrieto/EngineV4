# Reglas del Motor 3D

## C++ y Rendimiento
- Estándar: C++20. Sin excepciones (`-fno-exceptions`) ni RTTI (`-fno-rtti`) en el core.
- Convención de coordenadas: Mano derecha (Right-Handed), Y-Up (estándar glTF).
- Profundidad: Reverse-Z (near = 1.0, far = 0.0) con depth buffer `D32_SFLOAT`.
- Evita asignaciones dinámicas (`new`/`malloc`/`std::vector` sin `reserve`) en el bucle de render y físicas.
- Prioriza diseños cache-friendly (SoA para físicas y transformaciones).

## Render Multiplataforma (Vulkan + Metal)
- Cualquier recurso nuevo (Buffer, Texture, Pipeline) debe exponerse a través de la interfaz RHI existente, nunca llamando a `vk*` o `MTL*` desde el código de alto nivel.
- Todo shader nuevo debe tener su paritat funcional en GLSL (Vulkan) y MSL (Metal) o compilarse desde la misma fuente con SPIRV-Cross.

## Flujo de Git y Estado
- NUNCA modifiques más de una tarea del `PLAN.md` por sesión.
- Antes de dar una tarea por terminada, debe compilar sin warnings críticos y pasar `ctest`.
- Al terminar, actualiza `docs/STATE.md` y haz un commit atómico con formato: `[F0-01] Descripción breve`.