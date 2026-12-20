cmake_minimum_required(VERSION 3.22.1)
project(EngineV4_android LANGUAGES C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)

set(NATIVE_APP_GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")
if(NOT EXISTS "${NATIVE_APP_GLUE_DIR}/android_native_app_glue.c")
  message(FATAL_ERROR "android_native_app_glue not found at ${NATIVE_APP_GLUE_DIR}")
endif()

add_library(native_app_glue STATIC
  "${NATIVE_APP_GLUE_DIR}/android_native_app_glue.c"
)
target_include_directories(native_app_glue PUBLIC "${NATIVE_APP_GLUE_DIR}")

set(ENET_SOURCES
  "${PROJECT_ROOT}/src/enet/callbacks.c"
  "${PROJECT_ROOT}/src/enet/compress.c"
  "${PROJECT_ROOT}/src/enet/host.c"
  "${PROJECT_ROOT}/src/enet/list.c"
  "${PROJECT_ROOT}/src/enet/packet.c"
  "${PROJECT_ROOT}/src/enet/peer.c"
  "${PROJECT_ROOT}/src/enet/protocol.c"
  "${PROJECT_ROOT}/src/enet/unix.c"
)

set(CORE_SOURCES
  "${PROJECT_ROOT}/src/core/containers/Containers.cpp"
  "${PROJECT_ROOT}/src/core/math/AABB.cpp"
  "${PROJECT_ROOT}/src/core/math/Frustum.cpp"
  "${PROJECT_ROOT}/src/core/math/Mat4.cpp"
  "${PROJECT_ROOT}/src/core/math/MathCommon.cpp"
  "${PROJECT_ROOT}/src/core/math/Plane.cpp"
  "${PROJECT_ROOT}/src/core/math/Quat.cpp"
  "${PROJECT_ROOT}/src/core/math/Vec2.cpp"
  "${PROJECT_ROOT}/src/core/math/Vec3.cpp"
  "${PROJECT_ROOT}/src/core/math/Vec4.cpp"
  "${PROJECT_ROOT}/src/ecs/CommandBuffer.cpp"
  "${PROJECT_ROOT}/src/ecs/ComponentReflection.cpp"
  "${PROJECT_ROOT}/src/ecs/Entity.cpp"
  "${PROJECT_ROOT}/src/ecs/Registry.cpp"
  "${PROJECT_ROOT}/src/scene/SceneComponents.cpp"
  "${PROJECT_ROOT}/src/scene/Transform.cpp"
  "${PROJECT_ROOT}/src/audio/NullAudioBackend.cpp"
  "${PROJECT_ROOT}/src/assets/AssetManager.cpp"
  "${PROJECT_ROOT}/src/assets/AssetTypes.cpp"
)

set(RENDER_SOURCES
  "${PROJECT_ROOT}/src/render/core/CubeOrbitDemo.cpp"
  "${PROJECT_ROOT}/src/render/core/RenderAPI.cpp"
  "${PROJECT_ROOT}/src/render/core/RenderDevice.cpp"
  "${PROJECT_ROOT}/src/render/core/RenderGraph.cpp"
  "${PROJECT_ROOT}/src/render/core/Texture.cpp"
  "${PROJECT_ROOT}/src/render/backends/headless/HeadlessDevice.cpp"
  "${PROJECT_ROOT}/src/render/backends/metal/MetalDevice.cpp"
  "${PROJECT_ROOT}/src/render/backends/raylib/RaylibDevice.cpp"
  "${PROJECT_ROOT}/src/render/backends/vulkan/VulkanDevice.cpp"
)

set(GAME_SOURCES
  "${PROJECT_ROOT}/src/main.cpp"
  "${PROJECT_ROOT}/src/game/game.cpp"
  "${PROJECT_ROOT}/src/game/game_manager.cpp"
  "${PROJECT_ROOT}/src/game/game_scene.cpp"
  "${PROJECT_ROOT}/src/game/inventory_scene.cpp"
  "${PROJECT_ROOT}/src/game/potions_scene.cpp"
  "${PROJECT_ROOT}/src/game/scene.cpp"
  "${PROJECT_ROOT}/src/input/input_manager.cpp"
  "${PROJECT_ROOT}/src/ui/UI.cpp"
)

add_library(EngineV4 SHARED
  ${CORE_SOURCES}
  ${GAME_SOURCES}
  ${RENDER_SOURCES}
  ${ENET_SOURCES}
)

target_include_directories(EngineV4 PRIVATE "${PROJECT_ROOT}/include")
target_compile_definitions(EngineV4 PRIVATE
  PLATFORM_ANDROID
  HAS_FCNTL=1
  HAS_POLL=1
  HAS_INET_PTON=1
  HAS_INET_NTOP=1
  HAS_MSGHDR_FLAGS=1
  HAS_SOCKLEN_T=1
  HAS_GETADDRINFO=1
  HAS_GETNAMEINFO=1
)
target_link_options(EngineV4 PRIVATE "-u" "ANativeActivity_onCreate")
if(ANDROID_ABI STREQUAL "arm64-v8a" OR ANDROID_ABI STREQUAL "x86_64")
  target_link_options(EngineV4 PRIVATE "-Wl,-z,max-page-size=16384")
endif()
target_link_libraries(EngineV4 PRIVATE native_app_glue vulkan android log)
