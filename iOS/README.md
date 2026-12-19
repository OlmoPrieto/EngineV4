# iOS build

This directory contains the Xcode project for running Alchemistra on iOS (iPhone
and iPad, both physical devices and iOS Simulator). The shared game code remains
in `../src`, headers in `../include`, and assets in `../assets`.

iOS uses the custom `render::` abstraction with the native **Metal** backend
(`render::Backend::Metal`). Raylib is excluded on iOS.

## Requirements

- macOS with Xcode 15+ and iOS SDK
- Deployment target: iOS 15.0+

## C++ vs Objective-C++ split

All game logic, UI, ENet, `src/main.cpp`, `src/render/core/*`, and
`iOS/src/IOSPlatform.h` remain pure C++17 / C. Only the two platform layers that
directly talk to Apple's Objective-C frameworks use Objective-C++ (`.mm`):

- `iOS/src/IOSAppHost.mm`: minimal `UIApplicationMain` / `UIWindow` /
  `CAMetalLayer`-backed `UIView` / `CADisplayLink` host that drives the C++
  init/step/shutdown callbacks in `src/main.cpp`.
- `src/render/backends/metal/MetalDevice.mm`: shared macOS/iOS Metal renderer.

## Build and run in Xcode

1. Open `iOS/alchemistra.xcodeproj` in Xcode on your Mac.
2. Select the `alchemistra` scheme.
3. For an **iOS Simulator**, pick any iPhone simulator and click **Run** (no
   signing team needed).
4. For a **physical iPhone/iPad**, open target `alchemistra` -> **Signing &
   Capabilities**, choose your Apple Developer **Team**, and adjust the Bundle
   Identifier (`com.alchemistra.game`) if needed.

## Assets and shaders

Xcode packages `../assets` as a folder reference into `<App>.app/assets/`.
`render::ReadAssetBytes()` in `src/render/core/Texture.cpp` resolves bundle
paths in pure C++ via `_NSGetExecutablePath()`, so both textures
(`assets/*.png`) and Metal shaders (`assets/shaders/*.metal`) load directly from
the app bundle without requiring Objective-C `NSBundle` wrappers.

## Current porting boundary

- **Rendering & lifecycle:** Native Metal (`CAMetalLayer`) + `CADisplayLink`
  frame pacing + automatic pause when entering background.
- **Persistent saves (pending):** Save paths are still relative to the working
  directory and need to be mapped to the app's `Documents` / writable sandbox
  directory later.
- **Touch controls (pending):** UIKit touch events are not yet mapped to game
  input/pointer state.
