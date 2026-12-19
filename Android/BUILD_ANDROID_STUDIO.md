# Building Alchemistra for Android in Android Studio

Step-by-step guide to set up Android Studio, open the `Android/` project, and build and run Alchemistra on an Android Emulator or physical Android device using the native **Vulkan** backend (no raylib).

## 1. Prerequisites

Install **Android Studio** (Windows, macOS, or Linux), then open **Settings → Languages & Frameworks → Android SDK** and install:

- **SDK Platforms tab:**
  - **Android SDK Platform 36** (`compileSdk 36`, `targetSdk 36`; minimum supported device is `minSdk 24` / Android 7.0)
- **SDK Tools tab** *(check "Show Package Details" if needed)*:
  - **Android SDK Build-Tools** (latest for API 36)
  - **NDK (Side by side)** (provides `android_native_app_glue`, Vulkan headers/loader, and `glslc`)
  - **CMake 3.22.1**
  - **Android Emulator** & **Android SDK Platform-Tools** (`adb`)
- **JDK 17** (already bundled with Android Studio — verify under **Settings → Build, Execution, Deployment → Build Tools → Gradle → Gradle JDK**).

## 2. Get the project

Clone the repository (or pull the latest changes):

```bash
git clone <your-repo-url> alchemistra
cd alchemistra
git checkout render-backend
git pull
```

Verify the expected files exist:

- `Android/build.gradle`, `Android/settings.gradle`, `Android/app/build.gradle`
- `Android/app/src/main/AndroidManifest.xml`
- `Android/app/src/main/cpp/CMakeLists.txt`
- `src/`, `include/`, and `assets/` (including `assets/*.png` and `assets/shaders/*.{vert,frag}`)

No third-party raylib Android checkout is required — Android builds exclusively with the custom `render::` Vulkan backend.

## 3. Open the project in Android Studio

1. Launch Android Studio and click **Open**.
2. Select the **`Android`** folder inside the repository (not the repository root).
3. Wait for Gradle Sync to finish.
   - Because the Gradle wrapper files (`gradlew`, `gradle/wrapper/*`) are not committed yet, Android Studio will prompt or automatically configure the Gradle wrapper. If you prefer generating it from a terminal (requires Gradle installed), run inside `Android/`:
     ```bash
     gradle wrapper
     ```

## 4. Build and run on an Android Emulator (x86_64)

1. Open **Tools → Device Manager** and click **Create Virtual Device**.
2. Pick a phone profile (e.g., Pixel 7 / Pixel 8) and a **System Image** with **API 34–36** (`x86_64` or `arm64-v8a` on Apple Silicon Macs).
3. In the AVD's graphics settings, ensure hardware graphics acceleration is enabled (required for Vulkan support in the emulator).
4. Select the **`app`** run configuration and your virtual device in the top toolbar.
5. Click **Build → Make Project** (`Ctrl + F9` / `Cmd + F9`) to compile, or click **Run** (`Shift + F10` / `Ctrl + R`) to install and launch.

What Gradle does automatically during the build:
- Runs `compileVulkanShaders` before `merge*Assets`, compiling `assets/shaders/{sprite,triangle}.{vert,frag}` into SPIR-V (`shaders/*.spv`) using the NDK's `glslc`.
- Packages both `assets/` and the generated `shaders/*.spv` inside the APK.
- Runs CMake (`Android/app/src/main/cpp/CMakeLists.txt`) to build `libalchemistra.so` with `android_native_app_glue`, `vulkan`, `android`, and `log`.

## 5. Build and run on a physical Android device

1. On the phone, enable **Developer options** (**Settings → About phone → tap Build number 7 times**).
2. Enable **USB debugging** under **Settings → System → Developer options**.
3. Connect the device via USB and accept the **Allow USB debugging** prompt.
4. Make sure the device supports **Vulkan 1.0+** (Android 7.0+ with Vulkan drivers).
5. Select your connected phone in Android Studio's device selector and click **Run**.

## 6. Optional: Build from the command line

From the `Android/` directory (once the Gradle wrapper has been generated):

On Windows (PowerShell):

```powershell
.\gradlew.bat assembleDebug
```

On macOS / Linux:

```bash
./gradlew assembleDebug
```

The debug APK is written to:

```text
Android/app/build/outputs/apk/debug/app-debug.apk
```

To install via `adb`:

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

## 7. Runtime checks & Logcat

Open **Logcat** in Android Studio and filter by tags **`AlchemistraVulkan`** and **`AlchemistraAssets`** (or package `com.alchemistra.game`):

- Confirm Vulkan instance, `VK_KHR_android_surface`, physical/logical device, and swapchain initialize without errors.
- Confirm `shaders/*.spv` and `assets/*.png` load cleanly from the APK via `AAssetManager` and the `PLAY` button renders centered inside the letterboxed viewport.
- Confirm sending the app to the background and resuming recreates the surface and swapchain cleanly.

## 8. Troubleshooting

- **"CMake '3.22.1' was not found"**:
  - Install **CMake 3.22.1** in **SDK Manager → SDK Tools** (enable *Show Package Details*).
- **"NDK not configured" / missing `android_native_app_glue.c` or `glslc`**:
  - Install **NDK (Side by side)** in **SDK Manager → SDK Tools** and re-sync Gradle.
  - If `glslc` is still not found, verify your NDK contains `shader-tools/<host>/glslc` or set `VULKAN_SDK` in your environment.
- **Gradle Sync fails due to JDK version**:
  - Set **Gradle JDK** to **JDK 17** (bundled JetBrains Runtime) in Android Studio Settings.
- **Clean rebuild after CMake or shader changes**:
  - Run **Build → Clean Project** followed by **Build → Rebuild Project** (or `.\gradlew.bat clean assembleDebug`).
- **Expected current limitations**:
  - Touch controls (`OnAndroidInputEvent` in `src/render/backends/vulkan/VulkanDevice.cpp`) are not mapped yet.
  - Save file paths are not yet redirected to Android internal storage (`activity->internalDataPath`).
