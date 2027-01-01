cmake_minimum_required(VERSION 3.20)

# Independent game project target linking cleanly against EngineV4 (engine_core).
# Game-specific logic never leaks into engine_core.

add_library(template_game_lib STATIC
  src/TemplateGameApp.cpp
)

target_include_directories(template_game_lib
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(template_game_lib
  PUBLIC
    engine_core
)

target_compile_definitions(template_game_lib
  PUBLIC
    TEMPLATE_GAME_ROOT_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)

target_compile_features(template_game_lib PUBLIC ${ENGINE_CXX_STD_FEATURE})
set_target_properties(template_game_lib PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
  target_compile_options(template_game_lib PRIVATE
    /W4
    /permissive-
    /EHs-c-
    /GR-
  )
  target_compile_definitions(template_game_lib PRIVATE
    _HAS_EXCEPTIONS=0
  )
else()
  target_compile_options(template_game_lib PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -fno-exceptions
    -fno-rtti
  )
endif()

add_executable(template_game
  src/main.cpp
)

target_link_libraries(template_game
  PRIVATE
    template_game_lib
)

target_compile_features(template_game PRIVATE ${ENGINE_CXX_STD_FEATURE})
set_target_properties(template_game PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
  target_compile_options(template_game PRIVATE
    /W4
    /permissive-
    /EHs-c-
    /GR-
  )
  target_compile_definitions(template_game PRIVATE
    _HAS_EXCEPTIONS=0
  )
else()
  target_compile_options(template_game PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -fno-exceptions
    -fno-rtti
  )
endif()
