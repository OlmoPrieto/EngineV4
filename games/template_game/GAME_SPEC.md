# EngineV4 — Template Game Specification (`games/template_game/`)

## 1. Overview
`template_game` is the canonical standalone project template built on top of **EngineV4** (`engine_core`).
It demonstrates complete decoupling between the engine runtime and game-specific logic, targeting PC, Consoles, Meta Quest (XR), Android, and iOS.

## 2. Project Layout
```text
games/template_game/
├── CMakeLists.txt                  # Independent CMake target linking against engine_core
├── GAME_SPEC.md                    # This specification
├── game.json                       # Root SGameManifest v1 (boot scene, catalog, asset roots)
├── config/
│   └── default_bindings.json       # Factory default action bindings (Gameplay, Menu, Paused)
├── game_assets/
│   ├── audio/
│   │   ├── ui_confirm.wav          # UI / action confirmation SFX
│   │   └── portal_warp.wav         # Scene transition SFX
│   ├── prefabs/
│   │   └── player_drone.prefab     # Hierarchical player drone prefab (Transform + Light + AudioSource)
│   └── scenes/
│       ├── boot_scene.scene        # Initial menu & staging scene
│       └── arena_scene.scene       # Secondary gameplay arena scene
├── include/
│   └── TemplateGameApp.h           # game::IGameApp implementation header
└── src/
    ├── TemplateGameApp.cpp         # States (Menu, Gameplay, Paused), HUD, audio, prefab & warp event
    └── main.cpp                    # Standalone host bootstrap (CGameAppHost)
```

## 3. Multi-Root Asset Resolution
`CGameAppHost` mounts two asset roots into `assets::CAssetManager` from `game.json`:
1. **High Priority (`gameAssetsRoot`):** `games/template_game/game_assets` — game-specific scenes, prefabs, and audio.
2. **Fallback (`engineAssetsRoot`):** `assets` — shared EngineV4 base materials, shaders, and default resources (e.g. `materials/default_white.mat`, `materials/copper.mat`).

## 4. Gameplay Loop & Flow
1. **Boot (`boot_scene`):**
   - Loads `game.json`, configures multi-root `CAssetManager`, loads `config/default_bindings.json`, and boots `boot_scene.scene`.
   - Enters `EGameStateId::Menu` and renders the centered HUD menu (`PLAY` / `QUIT`) via `ui::CUiLayoutContext` + `ui::CUiNavigator` (ImGui-free).
2. **Start Gameplay:**
   - Activating `PLAY` (UI click/navigation or `UiConfirm`) plays `audio/ui_confirm.wav` on `EAudioBus::UI` and transitions to `EGameStateId::Gameplay`.
   - `CGameplayState::OnEnter` loads and spawns `prefabs/player_drone.prefab` into `ecs::CRegistry` and validates engine-root material loading (`materials/default_white.mat`).
3. **Input, Audio & Scene Transition Event:**
   - `Move` (`WASD` / Left Stick / Virtual Joystick) moves the spawned player drone in fixed-step simulation (`OnFixedUpdate`).
   - `Fire` / `Jump` plays an SFX pulse and increments `"action_triggers"` in `CPersistentGameStore`.
   - `Interact` (`E` / Gamepad West) or reaching the portal trigger zone (`x >= 4.0`) fires the gameplay warp event: plays `audio/portal_warp.wav`, transitions cleanly to `arena_scene` via `CSceneManager::LoadSceneImmediate`, and respawns the player drone in the new scene while preserving `CPersistentGameStore`.
4. **Play-In-Editor (PIE) Parity:**
   - Binding `CTemplateGameApp` to `game::CGameAppHost` and `editor::CPieSession::SetGameHook()` executes the exact same `IGameApp`, state machine, HUD, prefab spawn, and scene transition inside the editor viewport, restoring the pre-PIE scene snapshot cleanly on Stop.

## 5. Cloning for a New Game
1. Copy `games/template_game/` to `games/<my_game>/`.
2. Update `gameId`, `gameTitle`, and `scenes` in `game.json`.
3. Rename the CMake targets in `games/<my_game>/CMakeLists.txt` and register `add_subdirectory(games/<my_game>)` in the root `CMakeLists.txt`.
