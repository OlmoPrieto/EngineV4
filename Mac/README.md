# macOS build

Run:

```bash
./Mac/build_mac.sh
```

The executable is generated in `build/mac/EngineV4` and assets (including `assets/shaders/*.metal`) are copied to `build/mac/assets`.

Run with the native Metal backend:

```bash
cd build/mac && ./EngineV4 --play-metal
```

Or run with the Raylib reference backend:

```bash
cd build/mac && ./EngineV4 --play-raylib
```

See [METAL_BACKEND.md](../src/render/METAL_BACKEND.md) for architecture details and Vulkan comparison.
