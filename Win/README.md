# Windows game build

Open `EngineV4.slnx` in Visual Studio and build the `Debug|x64` configuration. The project includes Raylib and Vulkan render backends, plus the required Vulkan shaders and GLFW sources.

Run `.\EngineV4.exe --play-raylib` for Raylib or `.\EngineV4.exe --play-vulkan` for Vulkan. Set `VULKAN_SDK` if the SDK is installed outside the project file's default path. Raylib's DLL is copied beside the executable after building.
