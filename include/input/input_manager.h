#pragma once

#include "base/maths.h"
#include "base/types.h"
#include "render/Types.h"

#include <array>
#include <cstdint>

enum class EInputAction : uint8
{
  CONFIRM_DROP = 0,
  ROTATE_PIECE,
  SCENE_NEXT,
  SCENE_PREV,
  RESET_BOARD,
  BACK_OR_PAUSE,

  COUNT
};

struct SPointerState
{
  CVector2D m_v2Pos = CVector2D(0.0f, 0.0f);
  CVector2D m_v2StartPos = CVector2D(0.0f, 0.0f);
  CVector2D m_v2Delta = CVector2D(0.0f, 0.0f);
  float m_fHoldTime = 0.0f;
  bool m_bHasHover = true;
  bool m_bActive = false;
  bool m_bDown = false;
  bool m_bPressed = false;
  bool m_bReleased = false;
  bool m_bDragging = false;
  bool m_bTapped = false;
};

class CInputManager
{
public:
  CInputManager();

  void Update(float _fDt, const render::Rect &_oViewport, float _fVirtualWidth, float _fVirtualHeight);

  const SPointerState &GetPointer() const
  {
    return m_oPointer;
  }

  bool IsActionPressed(EInputAction _eAction) const;
  void TriggerAction(EInputAction _eAction);

  bool IsTouchMode() const
  {
    return m_bTouchMode;
  }

private:
  CVector2D ProjectToVirtual(const render::Vec2 &_v2ScreenPos, const render::Rect &_oViewport, float _fVirtualWidth,
                             float _fVirtualHeight) const;

  static constexpr float sm_fDragThreshold = 8.0f;
  static constexpr float sm_fTapMaxDuration = 0.25f;
  static constexpr float sm_fSwipeMinDistance = 60.0f;
  static constexpr float sm_fSwipeHorizontalRatio = 1.5f;

  SPointerState m_oPointer{};
  std::array<bool, (std::size_t)EInputAction::COUNT> m_abActions{};
  std::array<bool, (std::size_t)EInputAction::COUNT> m_abPendingActions{};
  std::int64_t m_iPrimaryTouchId = -1;
  bool m_bTouchMode = false;
  bool m_bHasInitializedPos = false;
};
