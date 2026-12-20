#!/bin/bash
set -e

# Script location: <project>/Mac/build_mac.sh
MAC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$MAC_DIR/.." && pwd)"
BUILD_DIR="$PROJECT_DIR/build/mac"
OUTPUT="$BUILD_DIR/EngineV4"

mkdir -p "$BUILD_DIR"

CPP_SOURCES=$(find "$PROJECT_DIR/src" -name "*.cpp" | sort)
OBJCPP_SOURCES=$(find "$PROJECT_DIR/src" -name "*.mm" | sort)
IMGUI_CPP_SOURCES="$PROJECT_DIR/dependencies/imgui/imgui.cpp $PROJECT_DIR/dependencies/imgui/imgui_demo.cpp $PROJECT_DIR/dependencies/imgui/imgui_draw.cpp $PROJECT_DIR/dependencies/imgui/imgui_tables.cpp $PROJECT_DIR/dependencies/imgui/imgui_widgets.cpp"
IMGUI_MM_SOURCES="$PROJECT_DIR/dependencies/imgui/backends/imgui_impl_metal.mm $PROJECT_DIR/dependencies/imgui/backends/imgui_impl_osx.mm"
LIBS=$(find "$PROJECT_DIR/lib/macos" -type d 2>/dev/null | sed 's/^/-L /' | tr '\n' ' ')

clang++ $CPP_SOURCES $OBJCPP_SOURCES $IMGUI_CPP_SOURCES $IMGUI_MM_SOURCES -o "$OUTPUT" -std=c++20 \
  -I"$PROJECT_DIR/include" \
  -I"$PROJECT_DIR/dependencies/imgui" \
  -I"$PROJECT_DIR/dependencies/imgui/backends" \
  $LIBS -lraylib \
  -framework Metal \
  -framework QuartzCore \
  -framework Cocoa \
  -framework CoreVideo \
  -framework IOKit \
  -framework OpenGL \
  -framework GameController

# Copy assets (including Metal shaders in assets/shaders/*.metal) beside the binary.
rm -rf "$BUILD_DIR/assets"
cp -R "$PROJECT_DIR/assets" "$BUILD_DIR/assets"

echo "Mac build completed: $OUTPUT"
echo "Run with Metal:  cd '$BUILD_DIR' && ./EngineV4 --play-metal"
echo "Run with Raylib: cd '$BUILD_DIR' && ./EngineV4 --play-raylib"
