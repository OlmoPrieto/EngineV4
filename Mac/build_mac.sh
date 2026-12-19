#!/bin/bash
set -e

# Script location: <project>/Mac/build_mac.sh
MAC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$MAC_DIR/.." && pwd)"
BUILD_DIR="$PROJECT_DIR/build/mac"
OUTPUT="$BUILD_DIR/alchemistra"

mkdir -p "$BUILD_DIR"

CPP_SOURCES=$(find "$PROJECT_DIR/src" -name "*.cpp" | sort)
OBJCPP_SOURCES=$(find "$PROJECT_DIR/src" -name "*.mm" | sort)
LIBS=$(find "$PROJECT_DIR/lib/macos" -type d 2>/dev/null | sed 's/^/-L /' | tr '\n' ' ')

clang++ $CPP_SOURCES $OBJCPP_SOURCES -o "$OUTPUT" -std=c++17 \
  -I"$PROJECT_DIR/include" \
  $LIBS -lraylib \
  -framework Metal \
  -framework QuartzCore \
  -framework Cocoa \
  -framework CoreVideo \
  -framework IOKit \
  -framework OpenGL

# Copy assets (including Metal shaders in assets/shaders/*.metal) beside the binary.
rm -rf "$BUILD_DIR/assets"
cp -R "$PROJECT_DIR/assets" "$BUILD_DIR/assets"

echo "Mac build completed: $OUTPUT"
echo "Run with Metal:  cd '$BUILD_DIR' && ./alchemistra --play-metal"
echo "Run with Raylib: cd '$BUILD_DIR' && ./alchemistra --play-raylib"
