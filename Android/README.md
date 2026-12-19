# Android build

This directory contains the Android Studio project and native CMake build. The
shared game code remains in `../src`, headers in `../include`, and assets in
`../assets`.

Android uses the custom `render::` abstraction with the native **Vulkan**
backend (`render::Backend::Vulkan`) and `android.app.NativeActivity` via
`android_native_app_glue`. Raylib is not built or linked on Android.

## Requirements

- Android Studio (recommended for installing and managing the SDK and NDK)
- Android SDK Platform 36 (`compileSdk 36`, `minSdk 24`, `targetSdk 36`)
- Android NDK (Side by side) — provides `android_native_app_glue`, Vulkan headers/loader, and `glslc`
- CMake 3.22.1
- JDK 17 (bundled with Android Studio)

Android Studio is not required to generate the project files. It is required
only if you want to use its IDE; command-line builds need the SDK, NDK, CMake,
JDK, and Gradle wrapper.

## Shaders and APK assets

`app/build.gradle` defines a `compileVulkanShaders` task that compiles
`../assets/shaders/{sprite,triangle}.{vert,frag}` into SPIR-V (`.spv`) using the
NDK's bundled `glslc` (falling back to `$VULKAN_SDK` or `PATH`) before
`merge*Assets` runs. Both `../assets` and the generated `shaders/*.spv` files
are packaged directly inside the APK's `assets/` directory.

## Build

Open this directory in Android Studio and let it install any missing SDK/NDK
components. Because the Gradle wrapper files are not checked in yet, generate a
wrapper from this directory (`gradle wrapper`) or let Android Studio create it.
Then build the `app` configuration, or run from the command line:

```powershell
.\gradlew.bat assembleDebug
```

The APK is written under `app/build/outputs/apk/debug/`. Supported ABIs are
`arm64-v8a`, `armeabi-v7a`, and `x86_64` (for Android Studio emulators).

## Current porting boundary

- **Rendering & windowing:** Native Vulkan surface (`VK_KHR_android_surface`) and
  `android_main` / `ALooper_pollOnce` lifecycle are wired in `src/main.cpp` and
  `src/render/backends/vulkan/VulkanDevice.cpp`.
- **APK asset loading:** `render::ReadAssetBytes()` in
  `src/render/core/Texture.cpp` reads packaged textures (`assets/*.png`) and
  SPIR-V shaders (`shaders/*.spv`) from the APK via `AAssetManager`.
- **Persistent saves (pending):** Save paths are still relative to the current
  working directory and need to be mapped to Android internal storage later.
- **Touch controls (pending):** `OnAndroidInputEvent` in `VulkanDevice.cpp` is
  currently a placeholder waiting for mobile input handling.
