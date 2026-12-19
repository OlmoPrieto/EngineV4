# Windows game build

Open `alchemistra.slnx` in Visual Studio and build the `Debug|x64` configuration. The project includes Raylib and Vulkan render backends, plus the required Vulkan shaders and GLFW sources.

Run `.\alchemistra.exe --play-raylib` for Raylib or `.\alchemistra.exe --play-vulkan` for Vulkan. Set `VULKAN_SDK` if the SDK is installed outside the project file's default path. Raylib's DLL is copied beside the executable after building.
