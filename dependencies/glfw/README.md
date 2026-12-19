# GLFW dependency

This folder contains GLFW 3.1.1 from the local `OLD-pong-dx` project because this environment could not reach the GLFW upstream repository. The upstream license is included in the source and public headers.

The Windows build currently compiles the Win32 backend directly from source. A small backport adds `GLFW_NO_API` support so Vulkan can own the graphics surface without creating an OpenGL context. This is a Windows bootstrap dependency; upgrade to a maintained GLFW release when network access is available, then remove the local backport.
