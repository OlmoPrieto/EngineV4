#!/bin/bash
set -e

# Script location: <project>/Mac/build_mac.sh
MAC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$MAC_DIR/.." && pwd)"
BUILD_DIR="$PROJECT_DIR/build/mac"
OBJ_DIR="$BUILD_DIR/obj"
OUTPUT="$BUILD_DIR/EngineV4"

mkdir -p "$BUILD_DIR" "$OBJ_DIR"

# Match libraylib.a architecture if the bundled archive does not include the host arch (e.g. x86_64-only on Apple Silicon).
ARCH_FLAGS=()
RAYLIB_ARCHIVE="$PROJECT_DIR/lib/macos/raylib/libraylib.a"
if [ -f "$RAYLIB_ARCHIVE" ]; then
  HOST_ARCH="$(uname -m)"
  RAYLIB_ARCHS="$(lipo -archs "$RAYLIB_ARCHIVE" 2>/dev/null || true)"
  if [ -n "$RAYLIB_ARCHS" ] && [[ " $RAYLIB_ARCHS " != *" $HOST_ARCH "* ]]; then
    TARGET_ARCH="${RAYLIB_ARCHS%% *}"
    echo "Note: libraylib.a only contains [$RAYLIB_ARCHS]; building for $TARGET_ARCH."
    ARCH_FLAGS=(-arch "$TARGET_ARCH")
  fi
fi

C_SOURCES=()
while IFS= read -r -d '' file; do
  C_SOURCES+=("$file")
done < <(find "$PROJECT_DIR/src" -name "*.c" ! -name "win32.c" -print0 | LC_ALL=C sort -z)

CPP_SOURCES=()
while IFS= read -r -d '' file; do
  CPP_SOURCES+=("$file")
done < <(find "$PROJECT_DIR/src" -name "*.cpp" -print0 | LC_ALL=C sort -z)

OBJCPP_SOURCES=()
while IFS= read -r -d '' file; do
  OBJCPP_SOURCES+=("$file")
done < <(find "$PROJECT_DIR/src" -name "*.mm" -print0 | LC_ALL=C sort -z)

IMGUI_CPP_SOURCES=(
  "$PROJECT_DIR/dependencies/imgui/imgui.cpp"
  "$PROJECT_DIR/dependencies/imgui/imgui_demo.cpp"
  "$PROJECT_DIR/dependencies/imgui/imgui_draw.cpp"
  "$PROJECT_DIR/dependencies/imgui/imgui_tables.cpp"
  "$PROJECT_DIR/dependencies/imgui/imgui_widgets.cpp"
  "$PROJECT_DIR/dependencies/ImGuizmo/src/ImGuizmo.cpp"
)
IMGUI_MM_SOURCES=(
  "$PROJECT_DIR/dependencies/imgui/backends/imgui_impl_metal.mm"
  "$PROJECT_DIR/dependencies/imgui/backends/imgui_impl_osx.mm"
)

LIB_FLAGS=()
if [ -d "$PROJECT_DIR/lib/macos" ]; then
  while IFS= read -r -d '' dir; do
    LIB_FLAGS+=(-L "$dir")
  done < <(find "$PROJECT_DIR/lib/macos" -type d -print0 | LC_ALL=C sort -z)
fi

# Compile C sources (e.g. ENet) with clang so C syntax is not compiled as C++.
C_OBJECTS=()
for src in "${C_SOURCES[@]}"; do
  rel="${src#$PROJECT_DIR/src/}"
  obj="$OBJ_DIR/${rel%.c}.o"
  mkdir -p "$(dirname "$obj")"
  clang "${ARCH_FLAGS[@]}" -c "$src" -o "$obj" -I"$PROJECT_DIR/include"
  C_OBJECTS+=("$obj")
done

LEGACY_CPP17=0
if clang++ -std=c++20 -x c++ -fsyntax-only - >/dev/null 2>&1 <<'EOF'
#include <algorithm>
#include <compare>
#include <concepts>
#include <iterator>
#include <memory_resource>
#include <ranges>
template <typename It>
struct S {
  using V = std::iterator_traits<It>::value_type;
};
template <typename T>
concept twc = std::three_way_comparable_with<T, T>;
bool eq(const int* a, const int* b) { return std::ranges::equal(a, a + 1, b, b + 1); }
auto cmp(const int* a, const int* b) { return std::lexicographical_compare_three_way(a, a + 1, b, b + 1); }
EOF
then
  CXX_STD="-std=c++20"
else
  LEGACY_CPP17=1
  CXX_STD="-std=c++17"
  echo "Note: Compiler lacks full C++20 support; building in legacy C++17 mode with fastgltf v0.8.0."
fi

# Third-party dependencies (ufbx, tinyobjloader_c, fastgltf + simdjson/simdutf, nlohmann/json)
DEPS_DIR="$BUILD_DIR/deps"
SIMDJSON_DIR="$DEPS_DIR/simdjson"
SIMDUTF_DIR="$DEPS_DIR/simdutf"
mkdir -p "$DEPS_DIR/obj" "$SIMDJSON_DIR" "$SIMDUTF_DIR"

fetch_dep() {
  local url="$1"
  local dest="$2"
  local expected_sha="$3"
  if [ -f "$dest" ]; then
    local actual_sha
    actual_sha="$(shasum -a 256 "$dest" | awk '{print $1}')"
    if [ "$actual_sha" = "$expected_sha" ]; then
      return 0
    fi
  fi
  echo "Downloading $(basename "$dest")..."
  curl -fsSL "$url" -o "$dest.tmp"
  local actual_sha
  actual_sha="$(shasum -a 256 "$dest.tmp" | awk '{print $1}')"
  if [ "$actual_sha" != "$expected_sha" ]; then
    rm -f "$dest.tmp"
    echo "Error: SHA256 mismatch for $dest" >&2
    return 1
  fi
  mv "$dest.tmp" "$dest"
}

fetch_dep "https://github.com/simdjson/simdjson/releases/download/v5.2.0/simdjson.h" \
  "$SIMDJSON_DIR/simdjson.h" "93317d8470f0e1f7bbb17a268b400838fd91372822c7b44740be3207b0f58bd5"
fetch_dep "https://github.com/simdjson/simdjson/releases/download/v5.2.0/simdjson.cpp" \
  "$SIMDJSON_DIR/simdjson.cpp" "44d9c6d24915f8f7f90f33fe1cd87b8f4f3f61533fafc87fa2235d25603593d8"

DEP_OBJECTS=()
compile_dep_c() {
  local src="$1"
  local obj="$2"
  shift 2
  if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ]; then
    clang "${ARCH_FLAGS[@]}" -c "$src" -o "$obj" "$@"
  fi
  DEP_OBJECTS+=("$obj")
}

compile_dep_cxx() {
  local src="$1"
  local obj="$2"
  shift 2
  if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ]; then
    clang++ "${ARCH_FLAGS[@]}" "$CXX_STD" -c "$src" -o "$obj" "$@"
  fi
  DEP_OBJECTS+=("$obj")
}

compile_dep_c "$PROJECT_DIR/dependencies/ufbx/ufbx.c" "$DEPS_DIR/obj/ufbx.o" \
  -I"$PROJECT_DIR/dependencies/ufbx"
compile_dep_c "$PROJECT_DIR/dependencies/tinyobjloader/src/tiny_obj_c.c" "$DEPS_DIR/obj/tiny_obj_c.o" \
  -std=c11 -DTOBJ_ENABLE_FILE_IO -I"$PROJECT_DIR/dependencies/tinyobjloader/src"
compile_dep_c "$PROJECT_DIR/dependencies/tinyobjloader/src/tobj_tess.c" "$DEPS_DIR/obj/tobj_tess.o" \
  -std=c11 -DTOBJ_ENABLE_FILE_IO -I"$PROJECT_DIR/dependencies/tinyobjloader/src"

compile_dep_cxx "$SIMDJSON_DIR/simdjson.cpp" "$DEPS_DIR/obj/simdjson.o" -I"$SIMDJSON_DIR"

EXTRA_CXX_FLAGS=()
if [ "$LEGACY_CPP17" -eq 1 ]; then
  FASTGLTF_DIR="$DEPS_DIR/fastgltf-v0.8.0"
  if [ ! -f "$FASTGLTF_DIR/include/fastgltf/core.hpp" ]; then
    mkdir -p "$FASTGLTF_DIR"
    git -C "$PROJECT_DIR/dependencies/fastgltf" archive v0.8.0 | tar -x -C "$FASTGLTF_DIR"
  fi
  for src in "$FASTGLTF_DIR/src/"*.cpp; do
    base="$(basename "$src" .cpp)"
    compile_dep_cxx "$src" "$DEPS_DIR/obj/fastgltf08_${base}.o" \
      -I"$FASTGLTF_DIR/include" \
      -I"$SIMDJSON_DIR"
  done
  EXTRA_CXX_FLAGS+=(-DENGINE_FASTGLTF_LEGACY_V08=1 -I"$FASTGLTF_DIR/include")
else
  fetch_dep "https://github.com/simdutf/simdutf/releases/download/v9.3.3/simdutf.h" \
    "$SIMDUTF_DIR/simdutf.h" "90d39faf26030d18a6caec00b34a09ca4855804e7c2a9d59bf93d5d506347486"
  fetch_dep "https://github.com/simdutf/simdutf/releases/download/v9.3.3/simdutf.cpp" \
    "$SIMDUTF_DIR/simdutf.cpp" "566033aa28edfaaa12aff8dfcfc720bc0dea0af1c0a0462bbd903c4cba1814b7"
  compile_dep_cxx "$SIMDUTF_DIR/simdutf.cpp" "$DEPS_DIR/obj/simdutf.o" -I"$SIMDUTF_DIR"
  for src in "$PROJECT_DIR/dependencies/fastgltf/src/"*.cpp; do
    base="$(basename "$src" .cpp)"
    compile_dep_cxx "$src" "$DEPS_DIR/obj/fastgltf_${base}.o" \
      -I"$PROJECT_DIR/dependencies/fastgltf/include" \
      -I"$SIMDJSON_DIR" \
      -I"$SIMDUTF_DIR"
  done
  EXTRA_CXX_FLAGS+=(-I"$PROJECT_DIR/dependencies/fastgltf/include")
fi

clang++ "${ARCH_FLAGS[@]}" "${CPP_SOURCES[@]}" "${OBJCPP_SOURCES[@]}" "${C_OBJECTS[@]}" "${DEP_OBJECTS[@]}" "${IMGUI_CPP_SOURCES[@]}" "${IMGUI_MM_SOURCES[@]}" \
  -o "$OUTPUT" "$CXX_STD" \
  -DTOBJ_ENABLE_FILE_IO \
  "${EXTRA_CXX_FLAGS[@]}" \
  -I"$PROJECT_DIR/include" \
  -I"$PROJECT_DIR/dependencies/imgui" \
  -I"$PROJECT_DIR/dependencies/imgui/backends" \
  -I"$PROJECT_DIR/dependencies/ImGuizmo/src" \
  -I"$PROJECT_DIR/dependencies/ufbx" \
  -I"$PROJECT_DIR/dependencies/tinyobjloader/src" \
  -I"$PROJECT_DIR/dependencies/json/include" \
  "${LIB_FLAGS[@]}" -lraylib \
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
