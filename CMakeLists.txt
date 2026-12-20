cmake_minimum_required(VERSION 3.20)

if(POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>,>")
endif()

project(EngineV4 VERSION 0.1.0 LANGUAGES C CXX)

option(ENGINE_BUILD_TESTS "Build EngineV4 unit tests" ON)
option(ENABLE_ASAN "Enable AddressSanitizer" OFF)

# Strip default MSVC exception flag from global flags so targets can choose
# /EHs-c- (core) or /EHsc (third-party test runner) without D9025 warnings.
if(MSVC)
  string(REGEX REPLACE "/EH[a-zA-Z-]*" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
  string(REGEX REPLACE "/GR-?" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
endif()

# ------------------------------------------------------------------------------
# AddressSanitizer (opcional, desactivado por defecto)
# ------------------------------------------------------------------------------
set(ASAN_DLL "")
if(ENABLE_ASAN)
  if(MSVC)
    add_compile_options(/fsanitize=address /Zi)
    get_filename_component(MSVC_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(ASAN_DLL "${MSVC_BIN_DIR}/clang_rt.asan_dynamic-x86_64.dll")
  else()
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address)
  endif()
endif()

# ------------------------------------------------------------------------------
# engine_core: Modular core static library (C++20, no exceptions, no RTTI)
# ------------------------------------------------------------------------------
add_library(engine_core STATIC
  src/core/containers/Containers.cpp
  src/core/math/AABB.cpp
  src/core/math/Frustum.cpp
  src/core/math/Mat4.cpp
  src/core/math/MathCommon.cpp
  src/core/math/Plane.cpp
  src/core/math/Quat.cpp
  src/core/math/Vec2.cpp
  src/core/math/Vec3.cpp
  src/core/math/Vec4.cpp
  src/ecs/CommandBuffer.cpp
  src/ecs/ComponentReflection.cpp
  src/ecs/Entity.cpp
  src/ecs/Registry.cpp
  src/audio/NullAudioBackend.cpp
  src/assets/AssetManager.cpp
  src/assets/AssetTypes.cpp
  src/scene/SceneComponents.cpp
  src/scene/Transform.cpp
)

target_include_directories(engine_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(engine_core PUBLIC cxx_std_20)
set_target_properties(engine_core PROPERTIES
  CXX_EXTENSIONS OFF
)

if(MSVC)
  target_compile_options(engine_core PRIVATE
    /W4
    /permissive-
    /EHs-c-
    /GR-
  )
  target_compile_definitions(engine_core PRIVATE
    _HAS_EXCEPTIONS=0
  )
else()
  target_compile_options(engine_core PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -fno-exceptions
    -fno-rtti
  )
endif()

# ------------------------------------------------------------------------------
# Unit Tests (Catch2 from local submodule)
# ------------------------------------------------------------------------------
if(ENGINE_BUILD_TESTS)
  enable_testing()

  set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
  set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)
  set(CATCH_DEVELOPMENT_BUILD OFF CACHE BOOL "" FORCE)
  set(CATCH_CONFIG_DISABLE_EXCEPTIONS ON CACHE BOOL "" FORCE)

  add_subdirectory(dependencies/Catch2)

  if(MSVC)
    target_compile_options(Catch2 PRIVATE /EHs-c- /GR-)
    target_compile_definitions(Catch2 PUBLIC _HAS_EXCEPTIONS=0)
    target_compile_options(Catch2WithMain PRIVATE /EHs-c- /GR-)
  else()
    target_compile_options(Catch2 PRIVATE -fno-exceptions -fno-rtti)
    target_compile_options(Catch2WithMain PRIVATE -fno-exceptions -fno-rtti)
  endif()

  function(engine_add_test TARGET_NAME TEST_NAME)
    add_executable(${TARGET_NAME} ${ARGN})

    target_link_libraries(${TARGET_NAME} PRIVATE
      engine_core
      Catch2::Catch2WithMain
    )

    target_compile_features(${TARGET_NAME} PRIVATE cxx_std_20)
    set_target_properties(${TARGET_NAME} PROPERTIES CXX_EXTENSIONS OFF)

    if(MSVC)
      target_compile_options(${TARGET_NAME} PRIVATE
        /W4
        /permissive-
        /EHs-c-
        /GR-
      )
      target_compile_definitions(${TARGET_NAME} PRIVATE
        _HAS_EXCEPTIONS=0
      )
    else()
      target_compile_options(${TARGET_NAME} PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -fno-exceptions
        -fno-rtti
      )
    endif()

    if(ENABLE_ASAN AND MSVC AND EXISTS "${ASAN_DLL}")
      add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${ASAN_DLL}"
          "$<TARGET_FILE_DIR:${TARGET_NAME}>"
        COMMENT "Copiando clang_rt.asan_dynamic-x86_64.dll junto a ${TARGET_NAME}"
      )
    endif()

    add_test(NAME ${TEST_NAME} COMMAND ${TARGET_NAME})
  endfunction()

  engine_add_test(test_math        core_math_tests        tests/core/math/test_math.cpp)
  engine_add_test(test_containers  core_containers_tests  tests/core/containers/test_containers.cpp)
  engine_add_test(test_ecs         ecs_tests              tests/ecs/test_ecs.cpp)
  engine_add_test(test_scene       scene_tests            tests/scene/test_scene.cpp)
  engine_add_test(test_assets      assets_tests           tests/assets/test_assets.cpp)
  engine_add_test(test_render_ring render_ring_tests
    tests/render/test_ring.cpp
    src/render/backends/headless/HeadlessDevice.cpp
  )
  engine_add_test(test_render_bindless render_bindless_tests
    tests/render/test_bindless.cpp
    src/render/backends/headless/HeadlessDevice.cpp
  )
  engine_add_test(test_render_graph render_graph_tests
    tests/render/test_render_graph.cpp
    src/render/core/RenderGraph.cpp
    src/render/core/CubeOrbitDemo.cpp
    src/render/backends/headless/HeadlessDevice.cpp
  )
endif()