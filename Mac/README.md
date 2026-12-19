# macOS build

Run:

```bash
./Mac/build_mac.sh
```

The executable is generated in `build/mac/alchemistra` and assets (including `assets/shaders/*.metal`) are copied to `build/mac/assets`.

Run with the native Metal backend:

```bash
cd build/mac && ./alchemistra --play-metal
```

Or run with the Raylib reference backend:

```bash
cd build/mac && ./alchemistra --play-raylib
```

See [METAL_BACKEND.md](../src/render/METAL_BACKEND.md) for architecture details and Vulkan comparison.
