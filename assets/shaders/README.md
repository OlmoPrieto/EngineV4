# Vulkan shader contract

The built-in sprite shaders define the vertex and descriptor layout used by the 2D batcher:

- Vertex inputs: `location 0` position `vec2`, `location 1` UV `vec2`, `location 2` tint `vec4`.
- Texture sampler: descriptor set `0`, binding `0`, `sampler2D`.
- Entry point: `main` for both stages.
- Push constants: 128 bytes shared by vertex and fragment stages.

The push-constant structure expected by the renderer is:

```glsl
layout(push_constant) uniform RendererPush {
    vec2 resolution;
    float renderTargetFlip;
    float time;
    vec4 userData[7];
} pushData;
```

Set `userData[N]` from C++ using `SetUniform(shader, "userN", values, count)` or `SetUniform(shader, "userData[N]", values, count)`. For example, `user2` writes the third `vec4`. The renderer fills resolution, render-target orientation, and elapsed time on every draw.

Compile GLSL to SPIR-V with the SDK compiler:

```powershell
& "$env:VULKAN_SDK\Bin\glslc.exe" custom.vert -o custom.vert.spv
& "$env:VULKAN_SDK\Bin\glslc.exe" custom.frag -o custom.frag.spv
```

Load the generated files with `LoadShader`, then select it with `UseShader`. Call `UseShader({})` to return to the built-in sprite shader. Custom shaders must keep the vertex inputs, sampler binding, and push-constant layout above so they can be used with the batcher.
