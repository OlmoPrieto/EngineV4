# Platform-Agnostic Input Architecture Proposal (PC + Mobile)

Reference design for Alchemistra's cross-platform input layer (`C++17`, aligned with `GEMINI.md`).

## Layer 1 — Raw Touch Support in `render::`

Add fixed-capacity touch tracking to `IRenderDevice` (no per-frame heap allocation):

```cpp
struct TouchPoint
{
  std::int64_t id = -1;
  Vec2 position{};      // Logical window/view coordinates
  bool active = false;
  bool pressed = false;
  bool released = false;
};
```

- `static constexpr std::size_t kMaxTouches = 8;`
- Public API in `render::`:
  - `std::size_t GetTouchCount();`
  - `TouchPoint GetTouch(std::size_t uIndex);`
- Platform hooks:
  - **Windows / macOS:** `GetTouchCount()` returns `0`; mouse + keyboard continue unchanged.
  - **Android (`VulkanDevice.cpp::OnAndroidInputEvent`):** decode `AMotionEvent` (`DOWN`, `POINTER_DOWN`, `MOVE`, `UP`, `POINTER_UP`, `CANCEL`), pointer IDs, and `(x, y)`.
  - **iOS (`IOSAppHost.mm` + `MetalDevice.mm`):** handle `touchesBegan` / `touchesMoved` / `touchesEnded` / `touchesCancelled` in `AlchemistraIOSMetalView` and forward `(id, x, y)` through a C++ bridge (`render::PushIOSTouchEvent(...)`).

## Layer 2 — Pure C++ `CInputManager` (`include/input/input_manager.h`, `src/input/input_manager.cpp`)

Updated once per frame at the start of `CGameManager::Loop()`. Projects pointer/touch coordinates into virtual `384x682` coordinates using `CGameManager::GetViewportRect()`.

### 1. Unified Pointer (`SPointerState`)

```cpp
struct SPointerState
{
  CVector2D m_v2Pos;       // Virtual canvas coordinates (384x682)
  CVector2D m_v2StartPos;  // Press origin
  CVector2D m_v2Delta;     // Delta since previous frame
  float     m_fHoldTime;   // Time held down
  bool      m_bHasHover;   // true on PC; false on touch
  bool      m_bActive;     // true on PC; on touch only while finger is down
  bool      m_bDown;       // Left mouse or primary touch held
  bool      m_bPressed;    // Rising edge this frame
  bool      m_bReleased;   // Falling edge this frame
  bool      m_bDragging;   // Moved past drag threshold (e.g., 8 virtual px)
  bool      m_bTapped;     // Released quickly without dragging (< 0.25s)
};
```

### 2. Semantic Actions (`EInputAction`)

```cpp
enum class EInputAction : uint8
{
  CONFIRM_DROP = 0, // Drop pending pieces on the board
  ROTATE_PIECE,     // Rotate pending pieces
  SCENE_NEXT,       // Next scene
  SCENE_PREV,       // Previous scene
  RESET_BOARD,      // Reset board
  BACK_OR_PAUSE,    // Escape / Back / Pause
  COUNT
};
```

- `bool IsActionPressed(EInputAction eAction) const;`
- `void TriggerAction(EInputAction eAction);` (allows HUD buttons on mobile to trigger the exact same actions as keyboard/mouse/gestures).

### 3. Platform Mappings

| Action | PC (Mouse + Keyboard) | Mobile (Touch) |
|---|---|---|
| `CONFIRM_DROP` | Left click (`Pressed`) | Pending choice: Option A (drag to aim, release to drop) or Option B (tap column to drop) |
| `ROTATE_PIECE` | Right click (`Pressed`) | Option A: quick tap without drag; Option B: HUD button / second finger |
| `SCENE_NEXT` / `SCENE_PREV` | `KEY_RIGHT` / `KEY_LEFT` | Horizontal swipe (`|dx| > 60` virtual px, `|dx| > |dy| * 1.5`) or HUD buttons |
| `RESET_BOARD` | `KEY_R` | Optional HUD button |
| `BACK_OR_PAUSE` | `KEY_ESCAPE` | Android Back button / HUD pause button |

## Integration Touchpoints

- `src/game/game_manager.cpp`: update `CInputManager` at top of `Loop()`, use `SCENE_NEXT` / `SCENE_PREV` / `BACK_OR_PAUSE`.
- `src/game/game.cpp`: use `GetPointer()` + `CONFIRM_DROP` / `ROTATE_PIECE` / `RESET_BOARD`.
- `src/game/potions_scene.cpp`: use `GetPointer()` (`m_v2Pos`, `m_bDown`).
- `src/ui/UI.cpp`: use `GetPointer()` (`m_v2Pos`, `m_bActive`, `m_bDown`, `m_bPressed`, `m_bReleased`) so mobile buttons do not stick in hover state.
- Register new `src/input/input_manager.cpp` in Windows (`Win/alchemistra.vcxproj`), Android (`CMakeLists.txt`), and iOS (`project.pbxproj`), then verify with `python scripts/check_platform_sources.py`.
