#include "input/input_manager.h"

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#include "render/RenderAPI.h"

#include <cmath>

CInputManager::CInputManager()
{
#if defined(__ANDROID__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
  m_bTouchMode = true;
#else
  m_bTouchMode = false;
#endif
}

CVector2D CInputManager::ProjectToVirtual(const render::Vec2 &_v2ScreenPos, const render::Rect &_oViewport,
                                          float _fVirtualWidth, float _fVirtualHeight) const
{
  const float fScaleX = _oViewport.width > 0.0f ? (_fVirtualWidth / _oViewport.width) : 1.0f;
  const float fScaleY = _oViewport.height > 0.0f ? (_fVirtualHeight / _oViewport.height) : 1.0f;
  return CVector2D((_v2ScreenPos.x - _oViewport.x) * fScaleX, (_v2ScreenPos.y - _oViewport.y) * fScaleY);
}

void CInputManager::Update(float _fDt, const render::Rect &_oViewport, float _fVirtualWidth, float _fVirtualHeight)
{
  // Consume actions triggered from UI controls during the previous frame.
  m_abActions = m_abPendingActions;
  m_abPendingActions.fill(false);

  if (!m_bHasInitializedPos)
  {
    m_oPointer.m_v2Pos = CVector2D(_fVirtualWidth * 0.5f, _fVirtualHeight * 0.5f);
    m_oPointer.m_v2StartPos = m_oPointer.m_v2Pos;
    m_bHasInitializedPos = true;
  }

  const std::size_t uTouchCount = render::GetTouchCount();
  const bool bMouseActivity =
      render::IsMouseButtonPressed(render::MouseButton::Left) ||
      render::IsMouseButtonPressed(render::MouseButton::Right) ||
      render::IsMouseButtonPressed(render::MouseButton::Middle);

  if (uTouchCount > 0)
    m_bTouchMode = true;
  else if (bMouseActivity)
    m_bTouchMode = false;

  const CVector2D v2PreviousPos = m_oPointer.m_v2Pos;
  m_oPointer.m_bPressed = false;
  m_oPointer.m_bReleased = false;
  m_oPointer.m_bTapped = false;

  if (m_bTouchMode)
  {
    m_oPointer.m_bHasHover = false;

    bool bFoundPrimary = false;
    render::TouchPoint oPrimaryTouch{};
    bool bSecondaryTouchPressed = false;

    if (m_iPrimaryTouchId >= 0)
    {
      for (std::size_t uIndex = 0; uIndex < uTouchCount; ++uIndex)
      {
        const render::TouchPoint oTouch = render::GetTouch(uIndex);
        if (oTouch.id == m_iPrimaryTouchId)
        {
          oPrimaryTouch = oTouch;
          bFoundPrimary = true;
          break;
        }
      }
    }

    if (!bFoundPrimary && m_iPrimaryTouchId < 0)
    {
      for (std::size_t uIndex = 0; uIndex < uTouchCount; ++uIndex)
      {
        const render::TouchPoint oTouch = render::GetTouch(uIndex);
        if (oTouch.pressed || !bFoundPrimary)
        {
          oPrimaryTouch = oTouch;
          bFoundPrimary = true;
          if (oTouch.pressed)
            break;
        }
      }
      if (bFoundPrimary)
      {
        m_iPrimaryTouchId = oPrimaryTouch.id;
        oPrimaryTouch.pressed = true;
      }
    }

    for (std::size_t uIndex = 0; uIndex < uTouchCount; ++uIndex)
    {
      const render::TouchPoint oTouch = render::GetTouch(uIndex);
      if (bFoundPrimary && oTouch.id != oPrimaryTouch.id && oTouch.pressed)
        bSecondaryTouchPressed = true;
    }

    if (bFoundPrimary)
    {
      m_oPointer.m_v2Pos = ProjectToVirtual(oPrimaryTouch.position, _oViewport, _fVirtualWidth, _fVirtualHeight);
      m_oPointer.m_bPressed = oPrimaryTouch.pressed;
      m_oPointer.m_bReleased = oPrimaryTouch.released;
      m_oPointer.m_bDown = !oPrimaryTouch.released;

      if (m_oPointer.m_bPressed)
      {
        m_oPointer.m_v2StartPos = m_oPointer.m_v2Pos;
        m_oPointer.m_v2Delta = CVector2D(0.0f, 0.0f);
        m_oPointer.m_fHoldTime = 0.0f;
        m_oPointer.m_bDragging = false;
      }
      else
      {
        m_oPointer.m_v2Delta = m_oPointer.m_v2Pos - v2PreviousPos;
        m_oPointer.m_fHoldTime += _fDt;
        const float fDx = m_oPointer.m_v2Pos.x - m_oPointer.m_v2StartPos.x;
        const float fDy = m_oPointer.m_v2Pos.y - m_oPointer.m_v2StartPos.y;
        if ((fDx * fDx + fDy * fDy) >= (sm_fDragThreshold * sm_fDragThreshold))
          m_oPointer.m_bDragging = true;
      }

      if (m_oPointer.m_bReleased)
      {
        const float fTotalDx = m_oPointer.m_v2Pos.x - m_oPointer.m_v2StartPos.x;
        const float fTotalDy = m_oPointer.m_v2Pos.y - m_oPointer.m_v2StartPos.y;
        m_oPointer.m_bTapped = !m_oPointer.m_bDragging && m_oPointer.m_fHoldTime <= sm_fTapMaxDuration;

        // Horizontal swipe switches scenes when the active scene allows scene changes.
        if (std::abs(fTotalDx) >= sm_fSwipeMinDistance &&
            std::abs(fTotalDx) >= std::abs(fTotalDy) * sm_fSwipeHorizontalRatio)
        {
          if (fTotalDx < 0.0f)
            m_abActions[(std::size_t)EInputAction::SCENE_NEXT] = true;
          else
            m_abActions[(std::size_t)EInputAction::SCENE_PREV] = true;
        }

        // Option A mobile gameplay controls: quick tap rotates, drag-and-release drops.
        if (m_oPointer.m_bTapped)
          m_abActions[(std::size_t)EInputAction::ROTATE_PIECE] = true;
        else
          m_abActions[(std::size_t)EInputAction::CONFIRM_DROP] = true;

        m_iPrimaryTouchId = -1;
      }
    }
    else
    {
      if (m_iPrimaryTouchId >= 0)
      {
        m_oPointer.m_bReleased = true;
        m_iPrimaryTouchId = -1;
      }
      m_oPointer.m_bDown = false;
      m_oPointer.m_bDragging = false;
      m_oPointer.m_fHoldTime = 0.0f;
      m_oPointer.m_v2Delta = CVector2D(0.0f, 0.0f);
    }

    if (bSecondaryTouchPressed)
      m_abActions[(std::size_t)EInputAction::ROTATE_PIECE] = true;

    m_oPointer.m_bActive = m_oPointer.m_bDown || m_oPointer.m_bReleased;

    // Android hardware/gesture Back is mapped to Key::Escape in VulkanDevice.
    if (render::IsKeyPressed(render::Key::Escape))
      m_abActions[(std::size_t)EInputAction::BACK_OR_PAUSE] = true;
    return;
  }

  // Desktop mode (mouse + keyboard): preserves existing PC controls identically.
  m_oPointer.m_bHasHover = true;
  m_oPointer.m_bActive = true;
  m_oPointer.m_v2Pos = ProjectToVirtual(render::GetMousePosition(), _oViewport, _fVirtualWidth, _fVirtualHeight);
  m_oPointer.m_v2Delta = m_oPointer.m_v2Pos - v2PreviousPos;
  m_oPointer.m_bDown = render::IsMouseButtonDown(render::MouseButton::Left);
  m_oPointer.m_bPressed = render::IsMouseButtonPressed(render::MouseButton::Left);
  m_oPointer.m_bReleased = render::IsMouseButtonReleased(render::MouseButton::Left);

  if (m_oPointer.m_bPressed)
  {
    m_oPointer.m_v2StartPos = m_oPointer.m_v2Pos;
    m_oPointer.m_fHoldTime = 0.0f;
    m_oPointer.m_bDragging = false;
  }
  else if (m_oPointer.m_bDown)
  {
    m_oPointer.m_fHoldTime += _fDt;
    const float fDx = m_oPointer.m_v2Pos.x - m_oPointer.m_v2StartPos.x;
    const float fDy = m_oPointer.m_v2Pos.y - m_oPointer.m_v2StartPos.y;
    if ((fDx * fDx + fDy * fDy) >= (sm_fDragThreshold * sm_fDragThreshold))
      m_oPointer.m_bDragging = true;
  }
  else
  {
    if (m_oPointer.m_bReleased)
      m_oPointer.m_bTapped = !m_oPointer.m_bDragging && m_oPointer.m_fHoldTime <= sm_fTapMaxDuration;
    m_oPointer.m_bDragging = false;
    m_oPointer.m_fHoldTime = 0.0f;
  }

  if (m_oPointer.m_bPressed)
    m_abActions[(std::size_t)EInputAction::CONFIRM_DROP] = true;
  if (render::IsMouseButtonPressed(render::MouseButton::Right))
    m_abActions[(std::size_t)EInputAction::ROTATE_PIECE] = true;
  if (render::IsKeyPressed(render::Key::Right))
    m_abActions[(std::size_t)EInputAction::SCENE_NEXT] = true;
  if (render::IsKeyPressed(render::Key::Left))
    m_abActions[(std::size_t)EInputAction::SCENE_PREV] = true;
  if (render::IsKeyPressed(render::Key::R))
    m_abActions[(std::size_t)EInputAction::RESET_BOARD] = true;
  if (render::IsKeyPressed(render::Key::Escape))
    m_abActions[(std::size_t)EInputAction::BACK_OR_PAUSE] = true;
}

bool CInputManager::IsActionPressed(EInputAction _eAction) const
{
  const std::size_t uIndex = (std::size_t)_eAction;
  return uIndex < m_abActions.size() && m_abActions[uIndex];
}

void CInputManager::TriggerAction(EInputAction _eAction)
{
  const std::size_t uIndex = (std::size_t)_eAction;
  if (uIndex < m_abPendingActions.size())
    m_abPendingActions[uIndex] = true;
}
