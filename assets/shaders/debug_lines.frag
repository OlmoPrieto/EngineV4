#version 450

// Debug line pass fragment shader (F4-05b).
layout(location = 0) in vec4 fragColor;
layout(location = 0) out vec4 outColor;

void main()
{
  outColor = fragColor;
}
