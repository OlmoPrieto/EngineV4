cmake_minimum_required(VERSION 3.20)

if(POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>,>")
endif()

project(EngineV4 VERSION 0.1.0 LANGUAGES C CXX)

option(ENGINE_BUILD_TESTS "Build EngineV4 unit tests" ON)

# Strip default MSVC exception flag from global flags so targets can choose
# /EHs-c- (core) or /EHsc (third-party test runner) without D9025 warnings.
if(MSVC)
  string(REGEX REPLACE "/EH[a-zA-Z-]*" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
  string(REGEX REPLACE "/GR-?" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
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

  add_executable(test_math
    tests/core/math/test_math.cpp
  )

  target_link_libraries(test_math PRIVATE
    engine_core
    Catch2::Catch2WithMain
  )

  target_compile_features(test_math PRIVATE cxx_std_20)
  set_target_properties(test_math PROPERTIES CXX_EXTENSIONS OFF)

  if(MSVC)
    target_compile_options(test_math PRIVATE
      /W4
      /permissive-
      /EHs-c-
      /GR-
    )
    target_compile_definitions(test_math PRIVATE
      _HAS_EXCEPTIONS=0
    )
  else()
    target_compile_options(test_math PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -fno-exceptions
      -fno-rtti
    )
  endif()

  add_test(NAME core_math_tests COMMAND test_math)

  add_executable(test_containers
    tests/core/containers/test_containers.cpp
  )

  target_link_libraries(test_containers PRIVATE
    engine_core
    Catch2::Catch2WithMain
  )

  target_compile_features(test_containers PRIVATE cxx_std_20)
  set_target_properties(test_containers PROPERTIES CXX_EXTENSIONS OFF)

  if(MSVC)
    target_compile_options(test_containers PRIVATE
      /W4
      /permissive-
      /EHs-c-
      /GR-
    )
    target_compile_definitions(test_containers PRIVATE
      _HAS_EXCEPTIONS=0
    )
  else()
    target_compile_options(test_containers PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -fno-exceptions
      -fno-rtti
    )
  endif()

  add_test(NAME core_containers_tests COMMAND test_containers)

  add_executable(test_ecs
    tests/ecs/test_ecs.cpp
  )

  target_link_libraries(test_ecs PRIVATE
    engine_core
    Catch2::Catch2WithMain
  )

  target_compile_features(test_ecs PRIVATE cxx_std_20)
  set_target_properties(test_ecs PROPERTIES CXX_EXTENSIONS OFF)

  if(MSVC)
    target_compile_options(test_ecs PRIVATE
      /W4
      /permissive-
      /EHs-c-
      /GR-
    )
    target_compile_definitions(test_ecs PRIVATE
      _HAS_EXCEPTIONS=0
    )
  else()
    target_compile_options(test_ecs PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -fno-exceptions
      -fno-rtti
    )
  endif()

  add_test(NAME ecs_tests COMMAND test_ecs)

  add_executable(test_scene
    tests/scene/test_scene.cpp
  )

  target_link_libraries(test_scene PRIVATE
    engine_core
    Catch2::Catch2WithMain
  )

  target_compile_features(test_scene PRIVATE cxx_std_20)
  set_target_properties(test_scene PROPERTIES CXX_EXTENSIONS OFF)

  if(MSVC)
    target_compile_options(test_scene PRIVATE
      /W4
      /permissive-
      /EHs-c-
      /GR-
    )
    target_compile_definitions(test_scene PRIVATE
      _HAS_EXCEPTIONS=0
    )
  else()
    target_compile_options(test_scene PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -fno-exceptions
      -fno-rtti
    )
  endif()

  add_test(NAME scene_tests COMMAND test_scene)
  add_executable(test_render_ring
    tests/render/test_ring.cpp
    src/render/backends/headless/HeadlessDevice.cpp
  )

  target_link_libraries(test_render_ring PRIVATE
    engine_core
    Catch2::Catch2WithMain
  )

  target_compile_features(test_render_ring PRIVATE cxx_std_20)
  set_target_properties(test_render_ring PROPERTIES CXX_EXTENSIONS OFF)

  if(MSVC)
    target_compile_options(test_render_ring PRIVATE
      /W4
      /permissive-
      /EHs-c-
      /GR-
    )
    target_compile_definitions(test_render_ring PRIVATE
      _HAS_EXCEPTIONS=0
    )
  else()
    target_compile_options(test_render_ring PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -fno-exceptions
      -fno-rtti
    )
  endif()

  add_test(NAME render_ring_tests COMMAND test_render_ring)
endif()
