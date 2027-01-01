# API del módulo `input` (Auto-generado)

> **NO editar a mano.** Regenerar con `python scripts/generate_api_index.py`.

## `include/input/input_manager.h`
- `enum class EInputAction : uint8`
  - `CONFIRM_DROP, ROTATE_PIECE, SCENE_NEXT, SCENE_PREV, RESET_BOARD, BACK_OR_PAUSE, COUNT`
- `struct SPointerState`
  - `CVector2D m_v2Pos = CVector2D(0.0f, 0.0f);`
  - `CVector2D m_v2StartPos = CVector2D(0.0f, 0.0f);`
  - `CVector2D m_v2Delta = CVector2D(0.0f, 0.0f);`
  - `float m_fHoldTime = 0.0f;`
  - `bool m_bHasHover = true;`
  - `bool m_bActive = false;`
  - `bool m_bDown = false;`
  - `bool m_bPressed = false;`
  - `bool m_bReleased = false;`
  - `bool m_bDragging = false;`
  - `bool m_bTapped = false;`
- `class CInputManager`
  - `CInputManager();`
  - `void Update(float _fDt, const render::Rect &_oViewport, float _fVirtualWidth, float _fVirtualHeight);`
  - `const SPointerState &GetPointer() const;`
  - `bool IsActionPressed(EInputAction _eAction) const;`
  - `void TriggerAction(EInputAction _eAction);`
  - `bool IsTouchMode() const;`
