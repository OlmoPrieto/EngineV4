#version 450

// Debug line pass vertex shader (F4-05b).
// Conventions: Right-Handed, Y-Up, Reverse-Z (near = 1.0, far = 0.0).
// Vertex stream (16 bytes/vertex):
//   location 0: vec3 world-space position
//   location 1: vec4 RGBA color (sourced from UByte4Norm)
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec4 inColor;

layout(location = 0) out vec4 fragColor;

layout(push_constant) uniform DebugLinePush
{
  mat4 viewProj;
} pushData;

void main()
{
  gl_Position = pushData.viewProj * vec4(inPosition, 1.0);
  fragColor = inColor;
}
