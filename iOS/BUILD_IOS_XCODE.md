# Building Alchemistra for iOS in Xcode

Step-by-step guide to clone/pull the repository on macOS and build and run Alchemistra on an iOS Simulator or a physical iPhone/iPad using Xcode.

## 1. Prerequisites on macOS

- **macOS** with **Xcode 15 or newer** installed from the Mac App Store.
- **iOS Platform Runtime / Simulator** installed in Xcode:
  - Open **Xcode → Settings → Components** (or **Platforms** in older Xcode versions) and make sure an **iOS Simulator** runtime (iOS 15.0+) is downloaded.
- **Git** (bundled with Xcode Command Line Tools). If prompted, install Command Line Tools with:
  ```bash
  xcode-select --install
  ```
- *(Optional, physical device only)* An **Apple ID** signed into **Xcode → Settings → Accounts** (a free Personal Team works for local development testing).

## 2. Get the project on your Mac

Clone the repository (or pull the latest changes on the branch where iOS support lives):

```bash
git clone <your-repo-url> alchemistra
cd alchemistra
git checkout render-backend
git pull
```

Verify the expected directories exist at the repository root:

- `iOS/alchemistra.xcodeproj`
- `src/`
- `include/`
- `assets/` (including `assets/*.png` and `assets/shaders/*.metal`)

No third-party package managers (CocoaPods, SwiftPM, Carthage, or raylib) are required for iOS.

## 3. Open the project in Xcode

From Terminal:

```bash
open iOS/alchemistra.xcodeproj
```

Or double-click `iOS/alchemistra.xcodeproj` in Finder.

## 4. Build and run on the iOS Simulator (fastest check, no signing needed)

1. In Xcode's top toolbar, confirm the selected scheme is **`alchemistra`**.
2. Click the destination selector next to the scheme and pick any **iPhone Simulator** (for example, `iPhone 16` or `iPhone 15`).
3. Press **`Cmd + B`** to build only, or **`Cmd + R`** to build and launch in the Simulator.

What should happen:
- Xcode compiles all C++17 / C sources (`src/main.cpp`, `src/game/*`, `src/ui/*`, `src/render/core/*`, `src/enet/*`) plus the two Objective-C++ bridges (`iOS/src/IOSAppHost.mm` and `src/render/backends/metal/MetalDevice.mm`).
- Xcode copies `../assets` into `<App>.app/assets/`.
- The app launches fullscreen in portrait mode using the native **Metal** backend.

## 5. Build and run on a physical iPhone or iPad

1. Connect your iPhone/iPad via USB (and unlock it, tapping **Trust** if prompted).
2. Enable **Developer Mode** on the device (iOS 16+): **Settings → Privacy & Security → Developer Mode**.
3. In Xcode's left Project Navigator, click the top-level **`alchemistra`** project node.
4. Select the **`alchemistra`** target and open the **Signing & Capabilities** tab.
5. Keep **Automatically manage signing** checked and select your **Team**.
6. If Xcode says the Bundle Identifier `com.alchemistra.game` is already taken by another developer account, change it to something unique (for example, `com.<yourname>.alchemistra`).
7. Select your connected iPhone/iPad in the top toolbar destination selector and press **`Cmd + R`**.
8. On the first install with a free Personal Team, trust your developer certificate on the device under **Settings → General → VPN & Device Management**.

## 6. Optional: Build from Terminal with `xcodebuild`

To verify compilation from the command line without opening the GUI (targeting the iOS Simulator without signing):

```bash
xcodebuild \
  -project iOS/alchemistra.xcodeproj \
  -scheme alchemistra \
  -configuration Debug \
  -sdk iphonesimulator \
  CODE_SIGNING_ALLOWED=NO \
  build
```

For a Release build:

```bash
xcodebuild \
  -project iOS/alchemistra.xcodeproj \
  -scheme alchemistra \
  -configuration Release \
  -sdk iphonesimulator \
  CODE_SIGNING_ALLOWED=NO \
  build
```

## 7. Quick runtime checks

Open Xcode's Debug Console (`Cmd + Shift + Y`) after launching and check:

- No `[Metal] Initialization error` or `[Metal] Shader load error` messages.
- The 5 game textures (`assets/triangle.png`, `square.png`, `pentagon.png`, `circle.png`, `potion.png`) and the default bitmap font render properly.
- Sending the app to the background (Home gesture / swipe up) and returning to the foreground pauses and resumes rendering cleanly without crashing.

## 8. Troubleshooting

- **"Signing for 'alchemistra' requires a development team"**:
  - For Simulator builds, make sure you selected a **Simulator** (not `Any iOS Device (arm64)`).
  - For physical devices, select a Team in **Signing & Capabilities** (Step 5).
- **"Unable to find utility 'simctl'" or missing iOS Simulator**:
  - Run `sudo xcode-select -s /Applications/Xcode.app/Contents/Developer` and install an iOS Simulator runtime in **Xcode → Settings → Components**.
- **Clean build after pulling changes**:
  - Press **`Cmd + Shift + K`** (Product → Clean Build Folder) and rebuild with **`Cmd + B`**.
- **Expected current limitations**:
  - Touch controls are not wired yet (the UI renders, but touch events are not yet mapped to game input).
  - Save file paths are not yet redirected to iOS's writable `Documents` sandbox directory.
