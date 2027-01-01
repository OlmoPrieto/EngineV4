#include "ui/UiNavigation.h"

#include "assets/AssetManager.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace ui
{

namespace
{

inline constexpr float kNavAxisThreshold = 0.45f;
inline constexpr float kNavInitialRepeatDelaySec = 0.32f;
inline constexpr float kNavRepeatIntervalSec = 0.12f;
inline constexpr float kNavMinConeCos = 0.25f;
inline constexpr float kNavPerpWeight = 2.5f;
inline constexpr float kRayDirMinLengthSq = 1e-8f;

[[nodiscard]] bool IsMenuInteractiveKind(EUiWidgetKind _eKind) noexcept
{
  return (_eKind != EUiWidgetKind::VirtualJoystick) && (_eKind != EUiWidgetKind::VirtualButton);
}

[[nodiscard]] const SUiInteractiveWidgetRecord* FindWidgetRecord(
    const std::vector<SUiInteractiveWidgetRecord>& _rvctWidgets,
    UiWidgetId _uWidgetId) noexcept
{
  if (_uWidgetId == kInvalidUiWidgetId)
  {
    return nullptr;
  }
  for (const SUiInteractiveWidgetRecord& oRec : _rvctWidgets)
  {
    if (oRec.m_uWidgetId == _uWidgetId)
    {
      return &oRec;
    }
  }
  return nullptr;
}

[[nodiscard]] UiWidgetId FindFirstFocusableWidget(
    const std::vector<SUiInteractiveWidgetRecord>& _rvctWidgets) noexcept
{
  for (const SUiInteractiveWidgetRecord& oRec : _rvctWidgets)
  {
    if ((oRec.m_uWidgetId != kInvalidUiWidgetId) &&
        oRec.m_bEnabled &&
        oRec.m_bFocusable &&
        IsMenuInteractiveKind(oRec.m_eKind))
    {
      return oRec.m_uWidgetId;
    }
  }
  return kInvalidUiWidgetId;
}

[[nodiscard]] const SUiPanelStyle& SelectPanelStyle(
    const SUiWidgetVisualTheme& _roTheme,
    bool _bEnabled,
    const SUiWidgetInteraction& _roInteraction) noexcept
{
  if (!_bEnabled)
  {
    return _roTheme.m_oDisabled;
  }
  if (_roInteraction.m_bHeld)
  {
    return _roTheme.m_oPressed;
  }
  if (_roInteraction.m_bFocused)
  {
    return _roTheme.m_oFocused;
  }
  if (_roInteraction.m_bHovered)
  {
    return _roTheme.m_oHovered;
  }
  return _roTheme.m_oNormal;
}

[[nodiscard]] SUiRect InsetRectHorizontal(const SUiRect& _roRect, float _fPaddingPx) noexcept
{
  const float fPad = std::max(0.0f, _fPaddingPx);
  const float fWidth = std::max(0.0f, _roRect.m_fWidth - 2.0f * fPad);
  return SUiRect{_roRect.m_fX + fPad, _roRect.m_fY, fWidth, _roRect.m_fHeight};
}

[[nodiscard]] core::math::Vec2 ReadGamepadDPadVector(const input::CInputSystem& _roInputSystem) noexcept
{
  for (uint8_t uPad = 0u; uPad < static_cast<uint8_t>(input::kMaxGamepads); ++uPad)
  {
    if (!_roInputSystem.IsGamepadConnected(uPad))
    {
      continue;
    }
    const bool bRight = _roInputSystem.IsGamepadButtonDown(input::EGamepadButton::DPadRight, uPad);
    const bool bLeft = _roInputSystem.IsGamepadButtonDown(input::EGamepadButton::DPadLeft, uPad);
    const bool bUp = _roInputSystem.IsGamepadButtonDown(input::EGamepadButton::DPadUp, uPad);
    const bool bDown = _roInputSystem.IsGamepadButtonDown(input::EGamepadButton::DPadDown, uPad);

    const float fX = (bRight ? 1.0f : 0.0f) - (bLeft ? 1.0f : 0.0f);
    const float fY = (bUp ? 1.0f : 0.0f) - (bDown ? 1.0f : 0.0f);
    if ((std::fabs(fX) > 0.5f) || (std::fabs(fY) > 0.5f))
    {
      return core::math::Vec2(fX, fY);
    }
  }
  return core::math::Vec2::Zero();
}

} // namespace

void CUiNavigator::ResetState() noexcept
{
  m_uFocusedWidgetId = kInvalidUiWidgetId;
  m_uHoveredWidgetId = kInvalidUiWidgetId;
  m_uActiveWidgetId = kInvalidUiWidgetId;
  m_uActivatedWidgetThisFrame = kInvalidUiWidgetId;

  m_v2EffectivePointerCanvasPos = core::math::Vec2::Zero();
  m_uPointerCanvasId = kScreenSpaceCanvasId;
  m_bPointerValid = false;
  m_bPointerDown = false;
  m_bPointerPressedThisFrame = false;
  m_bPointerReleasedThisFrame = false;
  m_fHorizontalAdjustStepDir = 0.0f;
  m_fNavRepeatCooldown = 0.0f;
  m_bNavHeldLastFrame = false;
  m_bCancelTriggeredThisFrame = false;

  m_oExplicitRayPointer = SUiRayPointerDesc{};
  m_bHasExplicitRayPointer = false;
  m_oLastWorldRayHit = SUiWorldRayHit{};
  m_uLastRayHitCanvasId = kScreenSpaceCanvasId;

  m_vctCachedWidgets.clear();
  m_dctVirtualSticks.clear();
  m_dctVirtualButtons.clear();
}

void CUiNavigator::UpdateNavigation(
    const CUiLayoutContext& _roLayoutContext,
    const input::CInputSystem& _roInputSystem,
    float _fDeltaSeconds) noexcept
{
  // Cache registered widgets from the provided layout snapshot (retains capacity).
  const auto& rvctSourceWidgets = _roLayoutContext.GetInteractiveWidgets();
  m_vctCachedWidgets.assign(rvctSourceWidgets.begin(), rvctSourceWidgets.end());

  const bool bPrevPointerDown = m_bPointerDown;

  m_uActivatedWidgetThisFrame = kInvalidUiWidgetId;
  m_bCancelTriggeredThisFrame = false;
  m_fHorizontalAdjustStepDir = 0.0f;
  m_oLastWorldRayHit = SUiWorldRayHit{};
  m_uLastRayHitCanvasId = kScreenSpaceCanvasId;

  // Validate existing focus against current widget list if widgets are present.
  if ((m_uFocusedWidgetId != kInvalidUiWidgetId) && !m_vctCachedWidgets.empty())
  {
    const SUiInteractiveWidgetRecord* pFocusedRec = FindWidgetRecord(m_vctCachedWidgets, m_uFocusedWidgetId);
    if ((pFocusedRec == nullptr) || !pFocusedRec->m_bEnabled || !pFocusedRec->m_bFocusable)
    {
      m_uFocusedWidgetId = kInvalidUiWidgetId;
    }
  }

  // Helper lambda to check if a touchId is currently captured by a virtual stick or virtual action button.
  const auto fnIsTouchCapturedByVirtual = [this](int64_t _iTouchId) noexcept -> bool
  {
    if (_iTouchId < 0)
    {
      return false;
    }
    for (const auto& oEntry : m_dctVirtualSticks)
    {
      if (oEntry.second.m_iCapturedTouchId == _iTouchId)
      {
        return true;
      }
    }
    for (const auto& oEntry : m_dctVirtualButtons)
    {
      if (oEntry.second.m_iCapturedTouchId == _iTouchId)
      {
        return true;
      }
    }
    return false;
  };

  // --------------------------------------------------------------------------
  // 1. Resolve effective pointer modality (3D Raycast > Free Touch > Mouse 2D)
  // --------------------------------------------------------------------------
  bool bPointerFromRay = false;
  bool bPointerFromTouch = false;
  bool bTouchCancelled = false;

  // 1A. 3D Raycast Pointer (explicit SUiRayPointerDesc or auto-derived XR RightHandAim pose).
  SUiRayPointerDesc oRayDesc{};
  if (m_bHasExplicitRayPointer)
  {
    oRayDesc = m_oExplicitRayPointer;
  }
  else
  {
    input::SInputPose6DoF oPose = _roInputSystem.GetActionPose6DoF(input::kActionRightHandPose);
    if (!oPose.IsTracked())
    {
      oPose = _roInputSystem.GetRawPose6DoF(input::EXrPoseSlot::RightHandAim);
    }
    if (oPose.IsTracked())
    {
      oRayDesc.m_v3Origin = oPose.m_v3Position;
      oRayDesc.m_v3Direction = core::math::Normalize(oPose.m_qOrientation.Rotate(core::math::Vec3(0.0f, 0.0f, -1.0f)));
      oRayDesc.m_fMaxDistance = 25.0f;
      oRayDesc.m_bEnabled = true;
      oRayDesc.m_bPrimaryDown =
          _roInputSystem.IsActionDown(input::kActionUiConfirm) ||
          _roInputSystem.IsActionDown(input::kActionFire);
    }
  }

  if (oRayDesc.m_bEnabled)
  {
    const float fDirLenSq = core::math::LengthSquared(oRayDesc.m_v3Direction);
    if (fDirLenSq > kRayDirMinLengthSq)
    {
      const core::math::Vec3 v3RayDirNorm = oRayDesc.m_v3Direction / std::sqrt(fDirLenSq);
      SUiWorldRayHit oBestHit{};
      UiCanvasId uBestCanvasId = kScreenSpaceCanvasId;

      for (const SUiCanvasDrawSlice& oSlice : _roLayoutContext.GetCanvasSlices())
      {
        if (oSlice.m_eProjectionMode != EUiProjectionMode::WorldSpace3D)
        {
          continue;
        }
        const SUiWorldRayHit oHit = IntersectRayWithWorldCanvas(
            oRayDesc.m_v3Origin,
            v3RayDirNorm,
            oSlice.m_oWorldDesc,
            oRayDesc.m_fMaxDistance);
        if (oHit.m_bHit && (!oBestHit.m_bHit || (oHit.m_fRayDistance < oBestHit.m_fRayDistance)))
        {
          oBestHit = oHit;
          uBestCanvasId = oSlice.m_uCanvasId;
        }
      }

      if (oBestHit.m_bHit)
      {
        m_oLastWorldRayHit = oBestHit;
        m_uLastRayHitCanvasId = uBestCanvasId;
        bPointerFromRay = true;

        m_bPointerValid = true;
        m_uPointerCanvasId = uBestCanvasId;
        m_v2EffectivePointerCanvasPos = oBestHit.m_v2CanvasPosition;
        m_bPointerDown = oRayDesc.m_bPrimaryDown;
        m_bPointerPressedThisFrame = oRayDesc.m_bPrimaryDown && !bPrevPointerDown;
        m_bPointerReleasedThisFrame = !oRayDesc.m_bPrimaryDown && bPrevPointerDown;
      }
    }
  }

  // 1B. Mobile Multi-Touch (first free touch not captured by a virtual joystick/button).
  if (!bPointerFromRay)
  {
    const input::STouchContactState* pSelectedTouch = nullptr;
    for (const input::STouchContactState& oContact : _roInputSystem.GetTouchContacts())
    {
      if ((oContact.m_iTouchId < 0) || fnIsTouchCapturedByVirtual(oContact.m_iTouchId))
      {
        continue;
      }
      const bool bRelevant =
          oContact.m_bActive ||
          oContact.m_bPressedThisFrame ||
          oContact.m_bReleasedThisFrame;
      if (!bRelevant)
      {
        continue;
      }

      if (pSelectedTouch == nullptr)
      {
        pSelectedTouch = &oContact;
      }
      else if (oContact.m_bPressedThisFrame && !pSelectedTouch->m_bPressedThisFrame)
      {
        pSelectedTouch = &oContact;
      }
      else if (oContact.m_bActive && !pSelectedTouch->m_bActive)
      {
        pSelectedTouch = &oContact;
      }
    }

    if (pSelectedTouch != nullptr)
    {
      bPointerFromTouch = true;
      m_bPointerValid = true;
      m_uPointerCanvasId = kScreenSpaceCanvasId;
      m_v2EffectivePointerCanvasPos = pSelectedTouch->m_v2Position;

      if (pSelectedTouch->m_ePhase == input::ETouchPhase::Cancelled)
      {
        bTouchCancelled = true;
        m_bPointerDown = false;
        m_bPointerPressedThisFrame = false;
        m_bPointerReleasedThisFrame = false;
      }
      else
      {
        const bool bIsEnded =
            pSelectedTouch->m_bReleasedThisFrame ||
            (pSelectedTouch->m_ePhase == input::ETouchPhase::Ended);
        m_bPointerDown = pSelectedTouch->m_bActive && !bIsEnded;
        m_bPointerPressedThisFrame = pSelectedTouch->m_bPressedThisFrame;
        m_bPointerReleasedThisFrame = bIsEnded;
      }
    }
  }

  // 1C. Mouse 2D fallback.
  if (!bPointerFromRay && !bPointerFromTouch)
  {
    const bool bMouseDown = _roInputSystem.IsMouseButtonDown(input::EMouseButton::Left);
    const bool bMousePressed = _roInputSystem.WasMouseButtonPressed(input::EMouseButton::Left);
    const bool bMouseReleased = _roInputSystem.WasMouseButtonReleased(input::EMouseButton::Left);
    const core::math::Vec2 v2MousePos = _roInputSystem.GetMousePosition();
    const core::math::Vec2 v2MouseDelta = _roInputSystem.GetMouseDelta();
    const bool bHasMouseActivity =
        (_roInputSystem.GetLastActiveDeviceType() == input::EInputDeviceType::Mouse) ||
        bMouseDown ||
        bMousePressed ||
        bMouseReleased ||
        (core::math::LengthSquared(v2MouseDelta) > 0.0f) ||
        (core::math::LengthSquared(v2MousePos) > 0.0f);

    if (bHasMouseActivity)
    {
      m_bPointerValid = true;
      m_uPointerCanvasId = kScreenSpaceCanvasId;
      m_v2EffectivePointerCanvasPos = v2MousePos;
      m_bPointerDown = bMouseDown;
      m_bPointerPressedThisFrame = bMousePressed;
      m_bPointerReleasedThisFrame = bMouseReleased;
    }
    else
    {
      m_bPointerValid = false;
      m_bPointerDown = false;
      m_bPointerPressedThisFrame = false;
      m_bPointerReleasedThisFrame = false;
    }
  }

  // --------------------------------------------------------------------------
  // 2. Hit-test effective pointer against cached widgets (top-most Z-order first)
  // --------------------------------------------------------------------------
  m_uHoveredWidgetId = kInvalidUiWidgetId;
  if (m_bPointerValid)
  {
    for (auto it = m_vctCachedWidgets.rbegin(); it != m_vctCachedWidgets.rend(); ++it)
    {
      const SUiInteractiveWidgetRecord& oRec = *it;
      if ((oRec.m_uWidgetId == kInvalidUiWidgetId) ||
          !oRec.m_bEnabled ||
          !IsMenuInteractiveKind(oRec.m_eKind))
      {
        continue;
      }
      if ((oRec.m_uCanvasId == m_uPointerCanvasId) &&
          oRec.m_oCanvasRect.Contains(m_v2EffectivePointerCanvasPos))
      {
        m_uHoveredWidgetId = oRec.m_uWidgetId;
        break;
      }
    }
  }

  // --------------------------------------------------------------------------
  // 3. Pointer press / hold / release -> click/tap/trigger activation
  // --------------------------------------------------------------------------
  if (bTouchCancelled)
  {
    m_uActiveWidgetId = kInvalidUiWidgetId;
  }
  else
  {
    if (m_bPointerPressedThisFrame)
    {
      if (m_uHoveredWidgetId != kInvalidUiWidgetId)
      {
        m_uActiveWidgetId = m_uHoveredWidgetId;
        const SUiInteractiveWidgetRecord* pHoveredRec = FindWidgetRecord(m_vctCachedWidgets, m_uHoveredWidgetId);
        if ((pHoveredRec != nullptr) && pHoveredRec->m_bFocusable)
        {
          m_uFocusedWidgetId = m_uHoveredWidgetId;
        }
      }
      else
      {
        m_uActiveWidgetId = kInvalidUiWidgetId;
      }
    }

    if (m_bPointerReleasedThisFrame)
    {
      if (m_uActiveWidgetId != kInvalidUiWidgetId)
      {
        if (m_uHoveredWidgetId == m_uActiveWidgetId)
        {
          m_uActivatedWidgetThisFrame = m_uActiveWidgetId;
        }
        m_uActiveWidgetId = kInvalidUiWidgetId;
      }
    }
    else if (!m_bPointerDown)
    {
      m_uActiveWidgetId = kInvalidUiWidgetId;
    }
  }

  // --------------------------------------------------------------------------
  // 4. Keyboard & Gamepad navigation (CInputSystem "Menu" / "Paused" actions)
  // --------------------------------------------------------------------------
  core::math::Vec2 v2NavInput = _roInputSystem.GetActionAxis2D(input::kActionUiNavigate);
  if ((std::fabs(v2NavInput.m_fX) < kNavAxisThreshold) &&
      (std::fabs(v2NavInput.m_fY) < kNavAxisThreshold) &&
      (_roInputSystem.IsContextActive(input::kContextMenu) ||
       _roInputSystem.IsContextActive(input::kContextPaused)))
  {
    v2NavInput = ReadGamepadDPadVector(_roInputSystem);
  }

  const bool bNavActive =
      (std::fabs(v2NavInput.m_fX) >= kNavAxisThreshold) ||
      (std::fabs(v2NavInput.m_fY) >= kNavAxisThreshold);

  bool bTriggerNavStep = false;
  if (bNavActive)
  {
    if (!m_bNavHeldLastFrame)
    {
      bTriggerNavStep = true;
      m_bNavHeldLastFrame = true;
      m_fNavRepeatCooldown = kNavInitialRepeatDelaySec;
    }
    else
    {
      const float fSafeDt = std::max(0.0f, _fDeltaSeconds);
      m_fNavRepeatCooldown -= fSafeDt;
      if (m_fNavRepeatCooldown <= 0.0f)
      {
        bTriggerNavStep = true;
        m_fNavRepeatCooldown = kNavRepeatIntervalSec;
      }
    }
  }
  else
  {
    m_bNavHeldLastFrame = false;
    m_fNavRepeatCooldown = 0.0f;
  }

  if (bTriggerNavStep)
  {
    const bool bHorizontal = (std::fabs(v2NavInput.m_fX) >= std::fabs(v2NavInput.m_fY));
    // Convert CInputSystem axis (+Y = Up) to 2D canvas coordinates (+Y = Down).
    const core::math::Vec2 v2CanvasDir = bHorizontal
                                             ? core::math::Vec2((v2NavInput.m_fX > 0.0f) ? 1.0f : -1.0f, 0.0f)
                                             : core::math::Vec2(0.0f, (v2NavInput.m_fY > 0.0f) ? -1.0f : 1.0f);

    if (m_uFocusedWidgetId == kInvalidUiWidgetId)
    {
      m_uFocusedWidgetId = FindFirstFocusableWidget(m_vctCachedWidgets);
    }
    else
    {
      const SUiInteractiveWidgetRecord* pCurrent = FindWidgetRecord(m_vctCachedWidgets, m_uFocusedWidgetId);
      if ((pCurrent != nullptr) && (pCurrent->m_eKind == EUiWidgetKind::Slider) && bHorizontal)
      {
        m_fHorizontalAdjustStepDir = (v2CanvasDir.m_fX > 0.0f) ? 1.0f : -1.0f;
      }
      else
      {
        const UiWidgetId uNextId = FindBestDirectionalNeighbor(m_vctCachedWidgets, m_uFocusedWidgetId, v2CanvasDir);
        if (uNextId != kInvalidUiWidgetId)
        {
          m_uFocusedWidgetId = uNextId;
        }
      }
    }
  }

  // Cancel action (Escape / Gamepad East).
  m_bCancelTriggeredThisFrame = _roInputSystem.WasActionPressed(input::kActionUiCancel);

  // Confirm action (Enter / Space / Gamepad South).
  if (_roInputSystem.WasActionPressed(input::kActionUiConfirm))
  {
    if (m_uFocusedWidgetId != kInvalidUiWidgetId)
    {
      const SUiInteractiveWidgetRecord* pFocused = FindWidgetRecord(m_vctCachedWidgets, m_uFocusedWidgetId);
      if ((pFocused == nullptr) || pFocused->m_bEnabled)
      {
        m_uActivatedWidgetThisFrame = m_uFocusedWidgetId;
      }
    }
    else
    {
      m_uFocusedWidgetId = FindFirstFocusableWidget(m_vctCachedWidgets);
    }
  }
}

SUiWidgetInteraction CUiNavigator::QueryInteraction(UiWidgetId _uWidgetId) const noexcept
{
  SUiWidgetInteraction oResult{};
  if (_uWidgetId == kInvalidUiWidgetId)
  {
    return oResult;
  }

  oResult.m_bHovered = (m_uHoveredWidgetId == _uWidgetId);
  oResult.m_bFocused = (m_uFocusedWidgetId == _uWidgetId);
  oResult.m_bHeld = (m_uActiveWidgetId == _uWidgetId);
  oResult.m_bActivated = (m_uActivatedWidgetThisFrame == _uWidgetId);

  if (m_bPointerValid)
  {
    const SUiInteractiveWidgetRecord* pRec = FindWidgetRecord(m_vctCachedWidgets, _uWidgetId);
    if ((pRec != nullptr) && (pRec->m_uCanvasId == m_uPointerCanvasId))
    {
      if (pRec->m_oCanvasRect.m_fWidth > 0.0f)
      {
        oResult.m_fPointerNormalizedX = std::clamp(
            (m_v2EffectivePointerCanvasPos.m_fX - pRec->m_oCanvasRect.m_fX) / pRec->m_oCanvasRect.m_fWidth,
            0.0f,
            1.0f);
      }
      if (pRec->m_oCanvasRect.m_fHeight > 0.0f)
      {
        oResult.m_fPointerNormalizedY = std::clamp(
            (m_v2EffectivePointerCanvasPos.m_fY - pRec->m_oCanvasRect.m_fY) / pRec->m_oCanvasRect.m_fHeight,
            0.0f,
            1.0f);
      }
    }
  }

  return oResult;
}

bool CUiNavigator::Button(
    CUiLayoutContext& _rLayout,
    UiWidgetId _uWidgetId,
    const SUiRect& _roRect,
    std::string_view _svLabel,
    const SUiWidgetVisualTheme& _roTheme,
    bool _bEnabled,
    const assets::CAssetManager* _pAssetManager) noexcept
{
  SUiInteractiveWidgetRecord oRec{};
  oRec.m_uWidgetId = _uWidgetId;
  oRec.m_uCanvasId = _rLayout.GetActiveCanvasId();
  oRec.m_oCanvasRect = _roRect;
  oRec.m_eKind = EUiWidgetKind::Button;
  oRec.m_bEnabled = _bEnabled;
  oRec.m_bFocusable = _bEnabled;
  _rLayout.RegisterInteractiveWidget(oRec);

  const SUiWidgetInteraction oInter = _bEnabled ? QueryInteraction(_uWidgetId) : SUiWidgetInteraction{};
  _rLayout.DrawPanel(_roRect, SelectPanelStyle(_roTheme, _bEnabled, oInter));

  if (!_svLabel.empty())
  {
    const SUiRect oTextBounds = InsetRectHorizontal(_roRect, 8.0f);
    (void)_rLayout.DrawTextUtf8(oTextBounds, _svLabel, _roTheme.m_oText, _pAssetManager);
  }

  return _bEnabled && oInter.m_bActivated;
}

bool CUiNavigator::Toggle(
    CUiLayoutContext& _rLayout,
    UiWidgetId _uWidgetId,
    const SUiRect& _roRect,
    std::string_view _svLabel,
    bool& _rbInOutValue,
    const SUiWidgetVisualTheme& _roTheme,
    bool _bEnabled,
    const assets::CAssetManager* _pAssetManager) noexcept
{
  SUiInteractiveWidgetRecord oRec{};
  oRec.m_uWidgetId = _uWidgetId;
  oRec.m_uCanvasId = _rLayout.GetActiveCanvasId();
  oRec.m_oCanvasRect = _roRect;
  oRec.m_eKind = EUiWidgetKind::Toggle;
  oRec.m_bEnabled = _bEnabled;
  oRec.m_bFocusable = _bEnabled;
  _rLayout.RegisterInteractiveWidget(oRec);

  const SUiWidgetInteraction oInter = _bEnabled ? QueryInteraction(_uWidgetId) : SUiWidgetInteraction{};
  bool bChanged = false;
  if (_bEnabled && oInter.m_bActivated)
  {
    _rbInOutValue = !_rbInOutValue;
    bChanged = true;
  }

  const SUiPanelStyle& roStyle = SelectPanelStyle(_roTheme, _bEnabled, oInter);
  _rLayout.DrawPanel(_roRect, roStyle);

  // Draw toggle indicator box on the left side of the widget.
  const float fPad = 8.0f;
  const float fBoxSize = std::clamp(_roRect.m_fHeight - 2.0f * fPad, 10.0f, 24.0f);
  const float fBoxY = _roRect.m_fY + (_roRect.m_fHeight - fBoxSize) * 0.5f;
  const SUiRect oBoxRect{_roRect.m_fX + fPad, fBoxY, fBoxSize, fBoxSize};

  SUiPanelStyle oBoxStyle{};
  oBoxStyle.m_oFillColor = _rbInOutValue ? _roTheme.m_oAccentFill : _roTheme.m_oNormal.m_oFillColor;
  oBoxStyle.m_oBorderColor = roStyle.m_oBorderColor;
  oBoxStyle.m_fCornerRadiusPx = 3.0f;
  oBoxStyle.m_fBorderWidthPx = 1.5f;
  _rLayout.DrawPanel(oBoxRect, oBoxStyle);

  if (!_svLabel.empty())
  {
    const float fTextStartX = oBoxRect.MaxX() + fPad;
    const float fTextWidth = std::max(0.0f, _roRect.MaxX() - fTextStartX - fPad);
    const SUiRect oTextBounds{fTextStartX, _roRect.m_fY, fTextWidth, _roRect.m_fHeight};
    (void)_rLayout.DrawTextUtf8(oTextBounds, _svLabel, _roTheme.m_oText, _pAssetManager);
  }

  return bChanged;
}

bool CUiNavigator::SliderFloat(
    CUiLayoutContext& _rLayout,
    UiWidgetId _uWidgetId,
    const SUiRect& _roRect,
    float& _rfInOutValue,
    float _fMinValue,
    float _fMaxValue,
    float _fKeyboardGamepadStep,
    const SUiWidgetVisualTheme& _roTheme,
    bool _bEnabled) noexcept
{
  SUiInteractiveWidgetRecord oRec{};
  oRec.m_uWidgetId = _uWidgetId;
  oRec.m_uCanvasId = _rLayout.GetActiveCanvasId();
  oRec.m_oCanvasRect = _roRect;
  oRec.m_eKind = EUiWidgetKind::Slider;
  oRec.m_bEnabled = _bEnabled;
  oRec.m_bFocusable = _bEnabled;
  _rLayout.RegisterInteractiveWidget(oRec);

  const float fMin = (_fMinValue <= _fMaxValue) ? _fMinValue : _fMaxValue;
  const float fMax = (_fMinValue <= _fMaxValue) ? _fMaxValue : _fMinValue;
  const float fRange = fMax - fMin;

  const float fOldValue = _rfInOutValue;
  _rfInOutValue = std::clamp(_rfInOutValue, fMin, fMax);

  const SUiWidgetInteraction oInter = _bEnabled ? QueryInteraction(_uWidgetId) : SUiWidgetInteraction{};
  const bool bSameCanvasPointer = m_bPointerValid && (m_uPointerCanvasId == _rLayout.GetActiveCanvasId());

  if (_bEnabled && (fRange > 0.0f))
  {
    // Pointer drag / click adjustment (Mouse, Touch, or 3D Raycast).
    if (bSameCanvasPointer &&
        (oInter.m_bHeld || (oInter.m_bActivated && m_bPointerReleasedThisFrame)) &&
        (_roRect.m_fWidth > 0.0f))
    {
      const float fNorm = std::clamp(
          (m_v2EffectivePointerCanvasPos.m_fX - _roRect.m_fX) / _roRect.m_fWidth,
          0.0f,
          1.0f);
      _rfInOutValue = fMin + fNorm * fRange;
    }

    // Keyboard / Gamepad horizontal step adjustment while focused.
    if (oInter.m_bFocused && (std::fabs(m_fHorizontalAdjustStepDir) > 0.5f))
    {
      const float fStep = (std::fabs(_fKeyboardGamepadStep) > 0.0f) ? std::fabs(_fKeyboardGamepadStep) : 0.05f;
      _rfInOutValue = std::clamp(_rfInOutValue + m_fHorizontalAdjustStepDir * fStep, fMin, fMax);
    }
  }

  const float fNormFill = (fRange > 0.0f) ? std::clamp((_rfInOutValue - fMin) / fRange, 0.0f, 1.0f) : 0.0f;
  const SUiPanelStyle& roTrackStyle = SelectPanelStyle(_roTheme, _bEnabled, oInter);
  _rLayout.DrawProgressBar(_roRect, fNormFill, roTrackStyle, _roTheme.m_oAccentFill);

  // Draw slider thumb knob.
  const float fThumbSize = std::clamp(_roRect.m_fHeight, 10.0f, 28.0f);
  const float fThumbCenterX = _roRect.m_fX + fNormFill * _roRect.m_fWidth;
  const float fThumbX = std::clamp(
      fThumbCenterX - fThumbSize * 0.5f,
      _roRect.m_fX,
      std::max(_roRect.m_fX, _roRect.MaxX() - fThumbSize));
  const float fThumbY = _roRect.m_fY + (_roRect.m_fHeight - fThumbSize) * 0.5f;

  SUiPanelStyle oThumbStyle{};
  oThumbStyle.m_oFillColor = _bEnabled ? render::Color{240, 244, 250, 255} : _roTheme.m_oDisabled.m_oBorderColor;
  oThumbStyle.m_oBorderColor = roTrackStyle.m_oBorderColor;
  oThumbStyle.m_fCornerRadiusPx = fThumbSize * 0.5f;
  oThumbStyle.m_fBorderWidthPx = 1.5f;
  _rLayout.DrawPanel(SUiRect{fThumbX, fThumbY, fThumbSize, fThumbSize}, oThumbStyle);

  return std::fabs(_rfInOutValue - fOldValue) > 1e-6f;
}

core::math::Vec2 CUiNavigator::VirtualJoystick2D(
    CUiLayoutContext& _rLayout,
    UiWidgetId _uWidgetId,
    const SUiVirtualJoystickDesc& _roDesc,
    input::CInputSystem& _rInputSystem) noexcept
{
  SUiInteractiveWidgetRecord oRec{};
  oRec.m_uWidgetId = _uWidgetId;
  oRec.m_uCanvasId = _rLayout.GetActiveCanvasId();
  oRec.m_oCanvasRect = _roDesc.m_oTouchZoneRect;
  oRec.m_eKind = EUiWidgetKind::VirtualJoystick;
  oRec.m_bEnabled = true;
  oRec.m_bFocusable = false;
  _rLayout.RegisterInteractiveWidget(oRec);

  SVirtualStickTouchTracker& oTracker = m_dctVirtualSticks[_uWidgetId];
  const core::math::Vec2 v2DefaultCenter = _roDesc.m_oTouchZoneRect.Center();

  const auto fnIsTouchUsedElsewhere = [this, _uWidgetId](int64_t _iTouchId) noexcept -> bool
  {
    for (const auto& oEntry : m_dctVirtualSticks)
    {
      if ((oEntry.first != _uWidgetId) && (oEntry.second.m_iCapturedTouchId == _iTouchId))
      {
        return true;
      }
    }
    for (const auto& oEntry : m_dctVirtualButtons)
    {
      if (oEntry.second.m_iCapturedTouchId == _iTouchId)
      {
        return true;
      }
    }
    return false;
  };

  core::math::Vec2 v2ActivePointerPos = v2DefaultCenter;
  bool bCaptured = false;

  // Validate existing touch capture.
  if (oTracker.m_iCapturedTouchId >= 0)
  {
    const input::STouchContactState* pTouch = _rInputSystem.FindTouchById(oTracker.m_iCapturedTouchId);
    if ((pTouch == nullptr) ||
        !pTouch->m_bActive ||
        (pTouch->m_ePhase == input::ETouchPhase::Ended) ||
        (pTouch->m_ePhase == input::ETouchPhase::Cancelled))
    {
      oTracker.m_iCapturedTouchId = -1;
      oTracker.m_v2CurrentAxis = core::math::Vec2::Zero();
    }
    else
    {
      v2ActivePointerPos = pTouch->m_v2Position;
      bCaptured = true;
    }
  }

  // Acquire a new uncaptured touch inside the touch zone.
  if ((oTracker.m_iCapturedTouchId < 0) && !oTracker.m_bMouseCaptured)
  {
    for (const input::STouchContactState& oContact : _rInputSystem.GetTouchContacts())
    {
      if ((oContact.m_iTouchId < 0) ||
          !oContact.m_bActive ||
          (oContact.m_ePhase == input::ETouchPhase::Ended) ||
          (oContact.m_ePhase == input::ETouchPhase::Cancelled))
      {
        continue;
      }
      if (fnIsTouchUsedElsewhere(oContact.m_iTouchId))
      {
        continue;
      }
      if (_roDesc.m_oTouchZoneRect.Contains(oContact.m_v2Position))
      {
        oTracker.m_iCapturedTouchId = oContact.m_iTouchId;
        oTracker.m_v2DynamicOrigin = _roDesc.m_bFloatingOriginOnTouch ? oContact.m_v2Position : v2DefaultCenter;
        v2ActivePointerPos = oContact.m_v2Position;
        bCaptured = true;
        break;
      }
    }
  }

  // Desktop / simulator mouse fallback when no touch is captured.
  if (!bCaptured)
  {
    if (oTracker.m_bMouseCaptured)
    {
      if (_rInputSystem.IsMouseButtonDown(input::EMouseButton::Left))
      {
        v2ActivePointerPos = _rInputSystem.GetMousePosition();
        bCaptured = true;
      }
      else
      {
        oTracker.m_bMouseCaptured = false;
        oTracker.m_v2CurrentAxis = core::math::Vec2::Zero();
      }
    }
    else if (_rInputSystem.WasMouseButtonPressed(input::EMouseButton::Left))
    {
      const core::math::Vec2 v2MousePos = _rInputSystem.GetMousePosition();
      if (_roDesc.m_oTouchZoneRect.Contains(v2MousePos))
      {
        oTracker.m_bMouseCaptured = true;
        oTracker.m_v2DynamicOrigin = _roDesc.m_bFloatingOriginOnTouch ? v2MousePos : v2DefaultCenter;
        v2ActivePointerPos = v2MousePos;
        bCaptured = true;
      }
    }
  }

  const float fOuterRadius = std::max(_roDesc.m_fOuterRadiusPx, 1.0f);
  const float fThumbRadius = std::max(_roDesc.m_fThumbRadiusPx, 4.0f);

  if (bCaptured)
  {
    const core::math::Vec2 v2DeltaPx = v2ActivePointerPos - oTracker.m_v2DynamicOrigin;
    const float fDistPx = core::math::Length(v2DeltaPx);
    const float fNormMag = std::clamp(fDistPx / fOuterRadius, 0.0f, 1.0f);
    const float fDeadzone = std::clamp(_roDesc.m_fDeadzoneRatio, 0.0f, 0.95f);

    if ((fNormMag <= fDeadzone) || (fDistPx <= 1e-5f))
    {
      oTracker.m_v2CurrentAxis = core::math::Vec2::Zero();
    }
    else
    {
      const float fScaledMag = std::clamp((fNormMag - fDeadzone) / (1.0f - fDeadzone), 0.0f, 1.0f);
      const float fInvDist = 1.0f / fDistPx;
      // Convert screen Y-down delta into CInputSystem Y-up Move/Look convention.
      oTracker.m_v2CurrentAxis = core::math::Vec2(
          v2DeltaPx.m_fX * fInvDist * fScaledMag,
          -v2DeltaPx.m_fY * fInvDist * fScaledMag);
    }

    if (_roDesc.m_uTargetActionId != input::kInvalidActionId)
    {
      _rInputSystem.InjectVirtualAxis2D(
          _roDesc.m_uTargetActionId,
          oTracker.m_v2CurrentAxis,
          _roDesc.m_uTargetContextId);
    }
  }
  else
  {
    oTracker.m_v2DynamicOrigin = v2DefaultCenter;
    oTracker.m_v2CurrentAxis = core::math::Vec2::Zero();
  }

  // Emit visual quads for joystick base and thumbstick knob.
  const core::math::Vec2 v2Origin = oTracker.m_v2DynamicOrigin;
  SUiPanelStyle oBaseStyle{};
  oBaseStyle.m_oFillColor = _roDesc.m_oBaseColor;
  oBaseStyle.m_oBorderColor = _roDesc.m_oThumbColor;
  oBaseStyle.m_fCornerRadiusPx = fOuterRadius;
  oBaseStyle.m_fBorderWidthPx = 2.0f;
  _rLayout.DrawPanel(
      SUiRect{v2Origin.m_fX - fOuterRadius, v2Origin.m_fY - fOuterRadius, fOuterRadius * 2.0f, fOuterRadius * 2.0f},
      oBaseStyle);

  const core::math::Vec2 v2ThumbCenter(
      v2Origin.m_fX + oTracker.m_v2CurrentAxis.m_fX * fOuterRadius,
      v2Origin.m_fY - oTracker.m_v2CurrentAxis.m_fY * fOuterRadius);
  SUiPanelStyle oThumbStyle{};
  oThumbStyle.m_oFillColor = _roDesc.m_oThumbColor;
  oThumbStyle.m_oBorderColor = _roDesc.m_oBaseColor;
  oThumbStyle.m_fCornerRadiusPx = fThumbRadius;
  oThumbStyle.m_fBorderWidthPx = 1.5f;
  _rLayout.DrawPanel(
      SUiRect{
          v2ThumbCenter.m_fX - fThumbRadius,
          v2ThumbCenter.m_fY - fThumbRadius,
          fThumbRadius * 2.0f,
          fThumbRadius * 2.0f},
      oThumbStyle);

  return oTracker.m_v2CurrentAxis;
}

bool CUiNavigator::VirtualActionButton(
    CUiLayoutContext& _rLayout,
    UiWidgetId _uWidgetId,
    const SUiVirtualButtonDesc& _roDesc,
    input::CInputSystem& _rInputSystem,
    const assets::CAssetManager* _pAssetManager) noexcept
{
  SUiInteractiveWidgetRecord oRec{};
  oRec.m_uWidgetId = _uWidgetId;
  oRec.m_uCanvasId = _rLayout.GetActiveCanvasId();
  oRec.m_oCanvasRect = _roDesc.m_oButtonRect;
  oRec.m_eKind = EUiWidgetKind::VirtualButton;
  oRec.m_bEnabled = true;
  oRec.m_bFocusable = false;
  _rLayout.RegisterInteractiveWidget(oRec);

  SVirtualButtonTouchTracker& oTracker = m_dctVirtualButtons[_uWidgetId];

  const auto fnIsTouchUsedElsewhere = [this, _uWidgetId](int64_t _iTouchId) noexcept -> bool
  {
    for (const auto& oEntry : m_dctVirtualSticks)
    {
      if (oEntry.second.m_iCapturedTouchId == _iTouchId)
      {
        return true;
      }
    }
    for (const auto& oEntry : m_dctVirtualButtons)
    {
      if ((oEntry.first != _uWidgetId) && (oEntry.second.m_iCapturedTouchId == _iTouchId))
      {
        return true;
      }
    }
    return false;
  };

  // Validate existing touch capture.
  if (oTracker.m_iCapturedTouchId >= 0)
  {
    const input::STouchContactState* pTouch = _rInputSystem.FindTouchById(oTracker.m_iCapturedTouchId);
    if ((pTouch == nullptr) ||
        !pTouch->m_bActive ||
        (pTouch->m_ePhase == input::ETouchPhase::Ended) ||
        (pTouch->m_ePhase == input::ETouchPhase::Cancelled))
    {
      oTracker.m_iCapturedTouchId = -1;
    }
  }

  // Acquire a new uncaptured touch inside the button rect.
  if ((oTracker.m_iCapturedTouchId < 0) && !oTracker.m_bMouseCaptured)
  {
    for (const input::STouchContactState& oContact : _rInputSystem.GetTouchContacts())
    {
      if ((oContact.m_iTouchId < 0) ||
          !oContact.m_bActive ||
          (oContact.m_ePhase == input::ETouchPhase::Ended) ||
          (oContact.m_ePhase == input::ETouchPhase::Cancelled))
      {
        continue;
      }
      if (fnIsTouchUsedElsewhere(oContact.m_iTouchId))
      {
        continue;
      }
      if (_roDesc.m_oButtonRect.Contains(oContact.m_v2Position))
      {
        oTracker.m_iCapturedTouchId = oContact.m_iTouchId;
        break;
      }
    }
  }

  // Desktop / simulator mouse fallback.
  if (oTracker.m_iCapturedTouchId < 0)
  {
    if (oTracker.m_bMouseCaptured)
    {
      if (!_rInputSystem.IsMouseButtonDown(input::EMouseButton::Left))
      {
        oTracker.m_bMouseCaptured = false;
      }
    }
    else if (_rInputSystem.WasMouseButtonPressed(input::EMouseButton::Left))
    {
      if (_roDesc.m_oButtonRect.Contains(_rInputSystem.GetMousePosition()))
      {
        oTracker.m_bMouseCaptured = true;
      }
    }
  }

  const bool bIsHeld = (oTracker.m_iCapturedTouchId >= 0) || oTracker.m_bMouseCaptured;
  if (bIsHeld && (_roDesc.m_uTargetActionId != input::kInvalidActionId))
  {
    _rInputSystem.InjectVirtualDigital(
        _roDesc.m_uTargetActionId,
        true,
        _roDesc.m_uTargetContextId);
  }

  _rLayout.DrawPanel(
      _roDesc.m_oButtonRect,
      bIsHeld ? _roDesc.m_oTheme.m_oPressed : _roDesc.m_oTheme.m_oNormal);
  if (!_roDesc.m_svLabel.empty())
  {
    const SUiRect oTextBounds = InsetRectHorizontal(_roDesc.m_oButtonRect, 6.0f);
    (void)_rLayout.DrawTextUtf8(oTextBounds, _roDesc.m_svLabel, _roDesc.m_oTheme.m_oText, _pAssetManager);
  }

  return bIsHeld;
}

UiWidgetId CUiNavigator::FindBestDirectionalNeighbor(
    const std::vector<SUiInteractiveWidgetRecord>& _rvctWidgets,
    UiWidgetId _uCurrentId,
    const core::math::Vec2& _rv2Dir) const noexcept
{
  const SUiInteractiveWidgetRecord* pCurrent = FindWidgetRecord(_rvctWidgets, _uCurrentId);
  if (pCurrent == nullptr)
  {
    return kInvalidUiWidgetId;
  }

  const float fDirLenSq = core::math::LengthSquared(_rv2Dir);
  if (fDirLenSq <= 1e-6f)
  {
    return kInvalidUiWidgetId;
  }
  const core::math::Vec2 v2DirNorm = _rv2Dir / std::sqrt(fDirLenSq);

  // 1. Check explicit neighbor overrides first.
  UiWidgetId uExplicitTarget = kInvalidUiWidgetId;
  if (std::fabs(v2DirNorm.m_fX) >= std::fabs(v2DirNorm.m_fY))
  {
    uExplicitTarget = (v2DirNorm.m_fX > 0.0f) ? pCurrent->m_uExplicitNavRight : pCurrent->m_uExplicitNavLeft;
  }
  else
  {
    uExplicitTarget = (v2DirNorm.m_fY > 0.0f) ? pCurrent->m_uExplicitNavDown : pCurrent->m_uExplicitNavUp;
  }

  if (uExplicitTarget != kInvalidUiWidgetId)
  {
    const SUiInteractiveWidgetRecord* pExplicitRec = FindWidgetRecord(_rvctWidgets, uExplicitTarget);
    if ((pExplicitRec != nullptr) &&
        pExplicitRec->m_bEnabled &&
        pExplicitRec->m_bFocusable &&
        IsMenuInteractiveKind(pExplicitRec->m_eKind))
    {
      return uExplicitTarget;
    }
  }

  // 2. Geometric 2D cone + weighted distance scoring on the same canvas.
  const core::math::Vec2 v2Origin = pCurrent->m_oCanvasRect.Center();
  UiWidgetId uBestId = kInvalidUiWidgetId;
  float fBestScore = std::numeric_limits<float>::max();

  for (const SUiInteractiveWidgetRecord& oCand : _rvctWidgets)
  {
    if ((oCand.m_uWidgetId == kInvalidUiWidgetId) ||
        (oCand.m_uWidgetId == _uCurrentId) ||
        !oCand.m_bEnabled ||
        !oCand.m_bFocusable ||
        !IsMenuInteractiveKind(oCand.m_eKind) ||
        (oCand.m_uCanvasId != pCurrent->m_uCanvasId))
    {
      continue;
    }

    const core::math::Vec2 v2Delta = oCand.m_oCanvasRect.Center() - v2Origin;
    const float fDistSq = core::math::LengthSquared(v2Delta);
    if (fDistSq <= 1e-4f)
    {
      continue;
    }

    const float fForward = core::math::Dot(v2Delta, v2DirNorm);
    if (fForward <= 1.0f)
    {
      continue;
    }

    const float fDist = std::sqrt(fDistSq);
    const float fCosAngle = fForward / fDist;
    if (fCosAngle < kNavMinConeCos)
    {
      continue;
    }

    const core::math::Vec2 v2Perp = v2Delta - (v2DirNorm * fForward);
    const float fPerpDist = core::math::Length(v2Perp);
    const float fScore = fForward + fPerpDist * kNavPerpWeight;
    if (fScore < fBestScore)
    {
      fBestScore = fScore;
      uBestId = oCand.m_uWidgetId;
    }
  }

  return uBestId;
}

} // namespace ui
