cmake_minimum_required(VERSION 3.20)

if(POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>,>")
endif()

project(EngineV4 VERSION 0.1.0 LANGUAGES C CXX)

option(ENGINE_BUILD_TESTS "Build EngineV4 unit tests" ON)
option(ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(ENGINE_LEGACY_CPP17 "Use C++17 and fastgltf v0.8.x for compilers without full C++20 support" OFF)

if(APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "AppleClang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS "14.0")
  if(NOT ENGINE_LEGACY_CPP17)
    message(STATUS "Detected AppleClang ${CMAKE_CXX_COMPILER_VERSION} (< 14.0); enabling ENGINE_LEGACY_CPP17 (C++17 + fastgltf v0.8.0).")
    set(ENGINE_LEGACY_CPP17 ON CACHE BOOL "Use C++17 and fastgltf v0.8.x for compilers without full C++20 support" FORCE)
  endif()
endif()

if(ENGINE_LEGACY_CPP17)
  set(ENGINE_CXX_STD_FEATURE cxx_std_17)
else()
  set(ENGINE_CXX_STD_FEATURE cxx_std_20)
endif()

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
# Third-party mesh importers via CMake FetchContent (fastgltf, ufbx, tinyobjloader)
# Uses local submodules under dependencies/ when present; falls back to Git fetch.
# Kept PRIVATE to engine_core so third-party types never leak outside src/assets/.
# ------------------------------------------------------------------------------
include(FetchContent)

set(FASTGLTF_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(FASTGLTF_ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FASTGLTF_ENABLE_DOCS OFF CACHE BOOL "" FORCE)
set(FASTGLTF_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(FASTGLTF_ENABLE_CPP_MODULES OFF CACHE BOOL "" FORCE)

if(ENGINE_LEGACY_CPP17)
  set(FASTGLTF_COMPILE_TARGET cxx_std_17 CACHE STRING "" FORCE)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/fastgltf/.git")
    FetchContent_Declare(fastgltf
      GIT_REPOSITORY "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/fastgltf"
      GIT_TAG        v0.8.0
      GIT_SHALLOW    TRUE
    )
  else()
    FetchContent_Declare(fastgltf
      GIT_REPOSITORY https://github.com/spnda/fastgltf.git
      GIT_TAG        v0.8.0
      GIT_SHALLOW    TRUE
    )
  endif()
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/fastgltf/CMakeLists.txt")
  FetchContent_Declare(fastgltf
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/fastgltf"
  )
else()
  FetchContent_Declare(fastgltf
    GIT_REPOSITORY https://github.com/spnda/fastgltf.git
    GIT_TAG        main
    GIT_SHALLOW    TRUE
  )
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/ufbx/ufbx.c")
  FetchContent_Declare(ufbx
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/ufbx"
  )
else()
  FetchContent_Declare(ufbx
    GIT_REPOSITORY https://github.com/ufbx/ufbx.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE
  )
endif()

set(TINYOBJLOADER_C_ENABLE_FILE_IO ON CACHE BOOL "" FORCE)
set(TINYOBJLOADER_C_ENABLE_MMAP OFF CACHE BOOL "" FORCE)
set(TINYOBJLOADER_C_ENABLE_SIMD OFF CACHE BOOL "" FORCE)
set(TINYOBJLOADER_C_ENABLE_MULTITHREADING OFF CACHE BOOL "" FORCE)
set(TINYOBJLOADER_BUILD_PHYS_LIBRARY OFF CACHE BOOL "" FORCE)
set(TINYOBJLOADER_BUILD_REFINE_LIBRARY OFF CACHE BOOL "" FORCE)
set(TINYOBJLOADER_C_BUILD_TESTS OFF CACHE BOOL "" FORCE)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/tinyobjloader/CMakeLists.txt")
  FetchContent_Declare(tinyobjloader
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/tinyobjloader"
  )
else()
  FetchContent_Declare(tinyobjloader
    GIT_REPOSITORY https://github.com/tinyobjloader/tinyobjloader.git
    GIT_TAG        release
    GIT_SHALLOW    TRUE
  )
endif()

FetchContent_MakeAvailable(fastgltf ufbx tinyobjloader)

set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
set(JSON_SystemInclude ON CACHE BOOL "" FORCE)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/json/CMakeLists.txt")
  FetchContent_Declare(nlohmann_json
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/json"
  )
else()
  FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.12.0
    GIT_SHALLOW    TRUE
  )
endif()

FetchContent_MakeAvailable(nlohmann_json)

if(NOT TARGET ufbx)
  add_library(ufbx STATIC "${ufbx_SOURCE_DIR}/ufbx.c")
  target_include_directories(ufbx SYSTEM PUBLIC "${ufbx_SOURCE_DIR}")
  add_library(ufbx::ufbx ALIAS ufbx)
endif()

# ------------------------------------------------------------------------------
# Dear ImGui + ImGuizmo static library (docking branch, no exceptions, no RTTI)
# ------------------------------------------------------------------------------
add_library(imgui_core STATIC
  dependencies/imgui/imgui.cpp
  dependencies/imgui/imgui_demo.cpp
  dependencies/imgui/imgui_draw.cpp
  dependencies/imgui/imgui_tables.cpp
  dependencies/imgui/imgui_widgets.cpp
  dependencies/ImGuizmo/src/ImGuizmo.cpp
)
target_include_directories(imgui_core SYSTEM PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/imgui
  ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/imgui/backends
  ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/ImGuizmo/src
)
target_compile_features(imgui_core PUBLIC ${ENGINE_CXX_STD_FEATURE})
set_target_properties(imgui_core PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
  target_compile_options(imgui_core PRIVATE /W0 /EHs-c- /GR-)
  target_compile_definitions(imgui_core PRIVATE _HAS_EXCEPTIONS=0 _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(imgui_core PRIVATE -w -fno-exceptions -fno-rtti)
endif()

# ------------------------------------------------------------------------------
# engine_core: Modular core static library (C++20, no exceptions, no RTTI)
# ------------------------------------------------------------------------------
add_library(engine_core STATIC
  src/core/containers/Containers.cpp
  src/core/jobs/JobSystem.cpp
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
  src/editor/EditorContext.cpp
  src/editor/MaterialEditorContext.cpp
  src/editor/PieSession.cpp
  src/editor/ReflectionInspector.cpp
  src/editor/TransformGizmoContext.cpp
  src/editor/ViewportPicking.cpp
  src/game/GameManifest.cpp
  src/game/GameStateMachine.cpp
  src/game/IGameApp.cpp
  src/game/SceneManager.cpp
  src/input/InputSystem.cpp
  src/input/UserSettingsStorage.cpp
  src/audio/AudioEcsSystem.cpp
  src/audio/AudioTypes.cpp
  src/audio/MiniaudioBackend.cpp
  src/audio/NullAudioBackend.cpp
  src/assets/AnimationClip.cpp
  src/assets/AssetCodecRegistry.cpp
  src/assets/AssetManager.cpp
  src/assets/AssetTypes.cpp
  src/assets/BinaryContainer.cpp
  src/assets/BinaryStream.cpp
  src/assets/codecs/GeometryAnimCodecs.cpp
  src/assets/codecs/SceneMaterialPsyCodecs.cpp
  src/assets/codecs/UiAudioConfigCodecs.cpp
  src/assets/FbxAnimationImporter.cpp
  src/assets/FbxMeshImporter.cpp
  src/assets/GltfAnimationImporter.cpp
  src/assets/GltfMeshImporter.cpp
  src/assets/MaterialAsset.cpp
  src/assets/MaterialLoader.cpp
  src/assets/MeshAsset.cpp
  src/assets/ObjMeshImporter.cpp
  src/assets/SkeletonAsset.cpp
  src/assets/TextureAsset.cpp
  src/assets/TextureLoader.cpp
  src/physics/CapsuleController.cpp
  src/physics/CollisionShapes.cpp
  src/physics/ContactSolver.cpp
  src/physics/ConvexHull.cpp
  src/physics/DynamicBVH.cpp
  src/physics/EPA.cpp
  src/physics/GJK.cpp
  src/physics/Narrowphase.cpp
  src/physics/PhysicsBody.cpp
  src/physics/PhysicsQueries.cpp
  src/physics/PhysicsWorld.cpp
  src/physics/RigidBodyPool.cpp
  src/psy/ChannelStore.cpp
  src/psy/EventRingBuffer.cpp
  src/psy/ParticleStorage.cpp
  src/psy/ParticleSystemAsset.cpp
  src/psy/ParticleSystemComponent.cpp
  src/psy/ParticleSystemInstance.cpp
  src/psy/ParticleSystemPool.cpp
  src/psy/Pcg32.cpp
  src/psy/PsyClock.cpp
  src/psy/PsyCulling.cpp
  src/psy/PsyCutout.cpp
  src/psy/PsyDebugDraw.cpp
  src/psy/PsyEmitter.cpp
  src/psy/PsyExpression.cpp
  src/psy/PsyExpressionCompiler.cpp
  src/psy/PsyHotReloader.cpp
  src/psy/PsyLoader.cpp
  src/psy/PsyLut.cpp
  src/psy/PsyModules.cpp
  src/psy/PsyRenderTypes.cpp
  src/psy/PsySamplers.cpp
  src/psy/PsySubEmitter.cpp
  src/psy/VfxBlackboard.cpp
  src/render/FrustumCuller.cpp
  src/render/SkinningSystem.cpp
  src/render/core/DebugDraw.cpp
  src/scene/PrefabAsset.cpp
  src/scene/SceneComponents.cpp
  src/scene/SceneSerializer.cpp
  src/scene/Transform.cpp
  src/ui/UiFontAsset.cpp
  src/ui/UiLayout.cpp
  src/ui/UiNavigation.cpp
)

target_include_directories(engine_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_include_directories(engine_core
  SYSTEM PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniaudio
)

if(APPLE)
  target_link_libraries(engine_core PRIVATE
    "-framework CoreAudio"
    "-framework AudioToolbox"
    "-framework CoreFoundation"
  )
elseif(UNIX)
  target_link_libraries(engine_core PRIVATE pthread m dl)
endif()

target_link_libraries(engine_core
  PRIVATE
    fastgltf::fastgltf
    ufbx::ufbx
    tinyobjloader_c
    nlohmann_json::nlohmann_json
)

# Clang targeting the Windows MSVC ABI omits compiler-rt builtins (e.g. __extendhfsf2
# required by fastgltf's _Float16 conversions) when CMake links with -nostdlib.
if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  execute_process(
    COMMAND "${CMAKE_CXX_COMPILER}" --print-resource-dir
    OUTPUT_VARIABLE CLANG_RESOURCE_DIR
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  find_library(CLANG_RT_BUILTINS
    NAMES clang_rt.builtins-x86_64 clang_rt.builtins
    PATHS "${CLANG_RESOURCE_DIR}/lib/windows"
    NO_DEFAULT_PATH
  )
  if(CLANG_RT_BUILTINS)
    target_link_libraries(engine_core PRIVATE "${CLANG_RT_BUILTINS}")
  endif()
endif()

if(ENGINE_LEGACY_CPP17)
  target_compile_definitions(engine_core PRIVATE ENGINE_FASTGLTF_LEGACY_V08=1)
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/game/GameStateMachine.cpp")
  target_compile_definitions(engine_core PRIVATE ENGINE_SCENEMANAGER_NO_STATEMACHINE_IMPL=1)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/vfs/VirtualFileSystem.cpp")
  target_compile_definitions(engine_core PRIVATE ENGINE_HAS_VFS_IMPL=1)
endif()

target_compile_features(engine_core PUBLIC ${ENGINE_CXX_STD_FEATURE})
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
# engine_cooker_lib + engine_cooker CLI (F8-02a)
# ------------------------------------------------------------------------------
add_library(engine_cooker_lib STATIC
  src/cooker/CookerTypes.cpp
  src/cooker/CookCacheManifest.cpp
  src/cooker/CookerPipeline.cpp
  src/cooker/GenericAssetCookers.cpp
)
target_link_libraries(engine_cooker_lib PUBLIC engine_core)
target_compile_features(engine_cooker_lib PUBLIC ${ENGINE_CXX_STD_FEATURE})
set_target_properties(engine_cooker_lib PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
  target_compile_options(engine_cooker_lib PRIVATE /W4 /permissive- /EHs-c- /GR-)
  target_compile_definitions(engine_cooker_lib PRIVATE _HAS_EXCEPTIONS=0)
else()
  target_compile_options(engine_cooker_lib PRIVATE -Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti)
endif()

add_executable(engine_cooker
  src/cooker/CookerMain.cpp
)
target_link_libraries(engine_cooker PRIVATE engine_cooker_lib)
target_compile_features(engine_cooker PRIVATE ${ENGINE_CXX_STD_FEATURE})
set_target_properties(engine_cooker PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
  target_compile_options(engine_cooker PRIVATE /W4 /permissive- /EHs-c- /GR-)
  target_compile_definitions(engine_cooker PRIVATE _HAS_EXCEPTIONS=0)
else()
  target_compile_options(engine_cooker PRIVATE -Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti)
endif()

# ------------------------------------------------------------------------------
# Game Projects (isolated targets linking against engine_core)
# ------------------------------------------------------------------------------
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/games/template_game/CMakeLists.txt")
  add_subdirectory(games/template_game)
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
  target_compile_features(Catch2 PUBLIC ${ENGINE_CXX_STD_FEATURE})
  target_compile_features(Catch2WithMain PRIVATE ${ENGINE_CXX_STD_FEATURE})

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

    target_compile_features(${TARGET_NAME} PRIVATE ${ENGINE_CXX_STD_FEATURE})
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

  # ----------------------------------------------------------------------------
  # Shared headless render & editor static library for tests
  # Avoids recompiling the same render/editor translation units per test target.
  # ----------------------------------------------------------------------------
  add_library(engine_headless_render STATIC
    src/editor/HierarchyPanel.cpp
    src/editor/InspectorPanel.cpp
    src/editor/MaterialEditorPanel.cpp
    src/editor/MetricsPanel.cpp
    src/editor/ParticleInspectorPanel.cpp
    src/editor/TransformGizmo.cpp
    src/psy/PsyRenderPass.cpp
    src/render/core/RenderGraph.cpp
    src/render/core/AnimationDemo.cpp
    src/render/core/CubeOrbitDemo.cpp
    src/render/core/DebugLinePass.cpp
    src/render/core/LightSyncSystem.cpp
    src/render/core/MaterialBindlessSystem.cpp
    src/render/core/MaterialMeshDemo.cpp
    src/render/core/PbrPass.cpp
    src/render/core/PbrSphereDemo.cpp
    src/render/core/PsyParticleDemo.cpp
    src/render/core/ShadowPass.cpp
    src/render/core/Viewport.cpp
    src/render/core/ImGuiPass.cpp
    src/render/backends/headless/HeadlessDevice.cpp
    src/ui/UiRenderPass.cpp
  )
  target_link_libraries(engine_headless_render PUBLIC
    engine_core
    imgui_core
  )
  target_compile_features(engine_headless_render PUBLIC ${ENGINE_CXX_STD_FEATURE})
  set_target_properties(engine_headless_render PROPERTIES CXX_EXTENSIONS OFF)
  if(MSVC)
    target_compile_options(engine_headless_render PRIVATE
      /W4
      /permissive-
      /EHs-c-
      /GR-
    )
    target_compile_definitions(engine_headless_render PRIVATE
      _HAS_EXCEPTIONS=0
    )
  else()
    target_compile_options(engine_headless_render PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -fno-exceptions
      -fno-rtti
    )
  endif()

  # Core, ECS, Scene & Assets tests
  engine_add_test(test_math             core_math_tests              tests/core/math/test_math.cpp)
  engine_add_test(test_containers       core_containers_tests        tests/core/containers/test_containers.cpp)
  engine_add_test(test_job_system       F5_00_JobSystem_tests        tests/core/jobs/test_job_system.cpp)
  engine_add_test(test_parallel_systems F5_00b_ParallelSystems_tests tests/core/jobs/test_parallel_systems.cpp)
  engine_add_test(test_ecs              ecs_tests                    tests/ecs/test_ecs.cpp)
  engine_add_test(test_scene            scene_tests                  tests/scene/test_scene.cpp)
  engine_add_test(test_scene_serializer scene_serializer_tests       tests/scene/test_scene_serializer.cpp)
  engine_add_test(test_assets           assets_tests                 tests/assets/test_assets.cpp)
  engine_add_test(test_binary_container F8_01a_BinaryContainer_tests tests/assets/test_binary_container.cpp)
  engine_add_test(test_codecs_geo       F8_01b_Geo_tests             tests/assets/test_codecs_geo.cpp)
  engine_add_test(test_codecs_scene     F8_01b_Scene_tests           tests/assets/test_codecs_scene.cpp)
  engine_add_test(test_codecs_ui_audio  F8_01b_UiAudio_tests         tests/assets/test_codecs_ui_audio.cpp)
  engine_add_test(test_cooker_core      F8_02a_Cooker_tests          tests/cooker/test_cooker_core.cpp)
  target_link_libraries(test_cooker_core PRIVATE engine_cooker_lib)
  engine_add_test(test_mesh_asset       mesh_asset_tests             tests/assets/test_mesh_asset.cpp)
  engine_add_test(test_mesh_importers   mesh_importers_tests         tests/assets/test_mesh_importers.cpp)
  engine_add_test(test_material_asset   material_asset_tests         tests/assets/test_material_asset.cpp)
  engine_add_test(test_skeletal_animation F5_01a_SkeletalAnimation_tests tests/assets/test_skeletal_animation.cpp)

  # Input & User Settings tests
  engine_add_test(test_input_system     F7_01_InputSystem_tests      tests/input/test_input_system.cpp)
  # Audio tests (F7-02a & F7-02b)
  engine_add_test(test_audio            F7_02_Audio_tests            tests/audio/test_audio.cpp)
  # Prefabs & Play-In-Editor tests (F7-03a & F7-03b)
  engine_add_test(test_prefabs_and_pie  F7_03_PrefabsAndPie_tests    tests/scene/test_prefabs_and_pie.cpp)
  # In-Game UI Render, Font & Layout tests (F7-04a)
  engine_add_test(test_ui_render        F7_04a_UiRender_tests        tests/ui/test_ui_render.cpp)
  # In-Game UI Navigation & Virtual Touch Controls tests (F7-04b)
  engine_add_test(test_ui_navigation    F7_04b_UiNavigation_tests    tests/ui/test_ui_navigation.cpp)
  # GameApp, game.json & StateMachine tests (F7-05a)
  engine_add_test(test_game_app         F7_05a_GameApp_tests         tests/game/test_game_app.cpp)
  # Scene Manager tests (F7-05b)
  engine_add_test(test_scene_manager    F7_05b_SceneManager_tests    tests/game/test_scene_manager.cpp)
  # Multi-root AssetManager & Template Game integration tests (F7-05c)
  engine_add_test(test_template_game    F7_05c_TemplateGame_tests    tests/game/test_template_game.cpp)
  target_link_libraries(test_template_game PRIVATE template_game_lib)

  # Physics tests
  engine_add_test(test_dynamic_bvh      physics_dynamic_bvh_tests    tests/physics/test_dynamic_bvh.cpp)
  engine_add_test(test_narrowphase      physics_narrowphase_tests    tests/physics/test_narrowphase.cpp)
  engine_add_test(test_gjk              physics_GJK_tests            tests/physics/test_gjk.cpp)
  engine_add_test(test_epa              physics_EPA_tests            tests/physics/test_epa.cpp)
  engine_add_test(test_physics_world    physics_world_tests          tests/physics/test_physics_world.cpp)
  engine_add_test(test_physics_queries  physics_queries_tests        tests/physics/test_physics_queries.cpp)

  # PSY Particle System tests
  engine_add_test(test_psy_core         F6_01a_PsyCore_tests         tests/psy/PsyCoreTests.cpp)
  engine_add_test(test_psy_lifecycle    F6_01b_PsyLifecycle_tests    tests/psy/PsyLifecycleTests.cpp)
  engine_add_test(test_psy_loader       F6_01c_PsyLoader_tests       tests/psy/PsyLoaderTests.cpp)
  engine_add_test(test_psy_emitter      F6_02a_PsyEmitter_tests      tests/psy/PsyEmitterTests.cpp)
  engine_add_test(test_psy_samplers     F6_02b_PsySamplers_tests     tests/psy/PsySamplersTests.cpp)
  engine_add_test(test_psy_expression   F6_02c_PsyExpression_tests   tests/psy/PsyExpressionTests.cpp)
  engine_add_test(test_psy_render       F6_03a_PsyRender_tests       tests/psy/PsyRenderTests.cpp)
  engine_add_test(test_psy_subemitter_culling F6_04a_PsySubEmitterCulling_tests tests/psy/PsySubEmitterCullingTests.cpp)
  engine_add_test(test_psy_ecs_editor   F6_04b_PsyEcsEditor_tests    tests/psy/PsyEcsEditorTests.cpp)

  # Render & Editor headless tests (linked against shared engine_headless_render)
  engine_add_test(test_render_ring            render_ring_tests            tests/render/test_ring.cpp)
  engine_add_test(test_render_bindless        render_bindless_tests        tests/render/test_bindless.cpp)
  engine_add_test(test_render_graph           render_graph_tests           tests/render/test_render_graph.cpp)
  engine_add_test(test_texture_bindless       texture_bindless_tests       tests/assets/test_texture_and_material_bindless.cpp)
  engine_add_test(test_async_assets           F5_00c_AsyncAssets_tests     tests/assets/test_async_assets.cpp)
  engine_add_test(test_imgui_pass             imgui_pass_tests             tests/render/test_imgui_pass.cpp)
  engine_add_test(test_viewport               viewport_tests               tests/render/test_viewport.cpp)
  engine_add_test(test_editor_panels          editor_panels_tests          tests/editor/test_editor_panels.cpp)
  engine_add_test(test_material_editor        material_editor_tests        tests/editor/test_material_editor.cpp)
  engine_add_test(test_transform_gizmo        transform_gizmo_tests        tests/editor/test_transform_gizmo.cpp)
  engine_add_test(test_viewport_picking       viewport_picking_tests       tests/editor/test_viewport_picking.cpp)
  engine_add_test(test_pbr_pass               pbr_pass_tests               tests/render/test_pbr_pass.cpp)
  engine_add_test(test_light_system           light_system_tests           tests/render/test_light_system.cpp)
  engine_add_test(test_shadow_pass            shadow_pass_tests            tests/render/test_shadow_pass.cpp)
  engine_add_test(test_skinning               F5_02_Skinning_tests         tests/render/test_skinning.cpp)
  engine_add_test(test_frustum_culling        F5_03a_FrustumCulling_tests  tests/render/test_frustum_culling.cpp)
  engine_add_test(test_compressed_textures    F5_03b_CompressedTextures_tests tests/render/test_compressed_textures.cpp)
  engine_add_test(test_metrics_panel          F5_03c_MetricsPanel_tests    tests/editor/test_metrics_panel.cpp)
  engine_add_test(test_debug_draw_and_capsule debug_draw_and_capsule_tests tests/render/test_debug_draw_and_capsule.cpp)

  foreach(_render_test
    test_render_ring
    test_render_bindless
    test_render_graph
    test_texture_bindless
    test_async_assets
    test_imgui_pass
    test_viewport
    test_editor_panels
    test_material_editor
    test_transform_gizmo
    test_viewport_picking
    test_pbr_pass
    test_light_system
    test_shadow_pass
    test_skinning
    test_frustum_culling
    test_compressed_textures
    test_metrics_panel
    test_debug_draw_and_capsule
    test_psy_render
    test_psy_ecs_editor
    test_ui_render
  )
    target_link_libraries(${_render_test} PRIVATE engine_headless_render)
  endforeach()
endif()