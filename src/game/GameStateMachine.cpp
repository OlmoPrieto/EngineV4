#include "game/GameStateMachine.h"

#include "input/InputSystem.h"

#include <algorithm>

namespace game
{

std::string_view GameStateIdToString(EGameStateId _eStateId) noexcept
{
  switch (_eStateId)
  {
    case EGameStateId::None:
      return "None";
    case EGameStateId::Menu:
      return "Menu";
    case EGameStateId::Loading:
      return "Loading";
    case EGameStateId::Gameplay:
      return "Gameplay";
    case EGameStateId::Paused:
      return "Paused";
    case EGameStateId::GameOver:
      return "GameOver";
    default:
      return "Custom";
  }
}

void CPersistentGameStore::Clear() noexcept
{
  m_dctEntries.clear();
}

void CPersistentGameStore::SetBool(std::string_view _svKey, bool _bValue)
{
  const uint64_t uKeyHash = HashKey(_svKey);
  if (uKeyHash == 0ull)
  {
    return;
  }

  SEntry& rEntry = m_dctEntries[uKeyHash];
  rEntry.m_sKeyName.assign(_svKey.begin(), _svKey.end());
  rEntry.m_eKind = EValueKind::Bool;
  rEntry.m_bBoolValue = _bValue;
  rEntry.m_iIntValue = 0;
  rEntry.m_fFloatValue = 0.0f;
  rEntry.m_sStringValue.clear();
}

void CPersistentGameStore::SetInt64(std::string_view _svKey, int64_t _iValue)
{
  const uint64_t uKeyHash = HashKey(_svKey);
  if (uKeyHash == 0ull)
  {
    return;
  }

  SEntry& rEntry = m_dctEntries[uKeyHash];
  rEntry.m_sKeyName.assign(_svKey.begin(), _svKey.end());
  rEntry.m_eKind = EValueKind::Int64;
  rEntry.m_bBoolValue = false;
  rEntry.m_iIntValue = _iValue;
  rEntry.m_fFloatValue = 0.0f;
  rEntry.m_sStringValue.clear();
}

void CPersistentGameStore::SetFloat(std::string_view _svKey, float _fValue)
{
  const uint64_t uKeyHash = HashKey(_svKey);
  if (uKeyHash == 0ull)
  {
    return;
  }

  SEntry& rEntry = m_dctEntries[uKeyHash];
  rEntry.m_sKeyName.assign(_svKey.begin(), _svKey.end());
  rEntry.m_eKind = EValueKind::Float;
  rEntry.m_bBoolValue = false;
  rEntry.m_iIntValue = 0;
  rEntry.m_fFloatValue = _fValue;
  rEntry.m_sStringValue.clear();
}

void CPersistentGameStore::SetString(std::string_view _svKey, std::string_view _svValue)
{
  const uint64_t uKeyHash = HashKey(_svKey);
  if (uKeyHash == 0ull)
  {
    return;
  }

  SEntry& rEntry = m_dctEntries[uKeyHash];
  rEntry.m_sKeyName.assign(_svKey.begin(), _svKey.end());
  rEntry.m_eKind = EValueKind::String;
  rEntry.m_bBoolValue = false;
  rEntry.m_iIntValue = 0;
  rEntry.m_fFloatValue = 0.0f;
  rEntry.m_sStringValue.assign(_svValue.begin(), _svValue.end());
}

bool CPersistentGameStore::GetBool(std::string_view _svKey, bool _bDefault) const noexcept
{
  const uint64_t uKeyHash = HashKey(_svKey);
  if (uKeyHash == 0ull)
  {
    return _bDefault;
  }

  const auto itEntry = m_dctEntries.find(uKeyHash);
  if (itEntry == m_dctEntries.end() ||
      itEntry->second.m_eKind != EValueKind::Bool ||
      itEntry->second.m_sKeyName != _svKey)
  {
    return _bDefault;
  }

  return itEntry->second.m_bBoolValue;
}

int64_t CPersistentGameStore::GetInt64(std::string_view _svKey, int64_t _iDefault) const noexcept
{
  const uint64_t uKeyHash = HashKey(_svKey);
  if (uKeyHash == 0ull)
  {
    return _iDefault;
  }

  const auto itEntry = m_dctEntries.find(uKeyHash);
  if (itEntry == m_dctEntries.end() ||
      itEntry->second.m_eKind != EValueKind::Int64 ||
      itEntry->second.m_sKeyName != _svKey)
  {
    return _iDefault;
  }

  return itEntry->second.m_iIntValue;
}

float CPersistentGameStore::GetFloat(std::string_view _svKey, float _fDefault) const noexcept
{
  const uint64_t uKeyHash = HashKey(_svKey);
  if (uKeyHash == 0ull)
  {
    return _fDefault;
  }

  const auto itEntry = m_dctEntries.find(uKeyHash);
  if (itEntry == m_dctEntries.end() ||
      itEntry->second.m_eKind != EValueKind::Float ||
      itEntry->second.m_sKeyName != _svKey)
  {
    return _fDefault;
  }

  return itEntry->second.m_fFloatValue;
}

std::string_view CPersistentGameStore::GetString(
    std::string_view _svKey,
    std::string_view _svDefault) const noexcept
{
  const uint64_t uKeyHash = HashKey(_svKey);
  if (uKeyHash == 0ull)
  {
    return _svDefault;
  }

  const auto itEntry = m_dctEntries.find(uKeyHash);
  if (itEntry == m_dctEntries.end() ||
      itEntry->second.m_eKind != EValueKind::String ||
      itEntry->second.m_sKeyName != _svKey)
  {
    return _svDefault;
  }

  return itEntry->second.m_sStringValue;
}

bool CPersistentGameStore::HasKey(std::string_view _svKey) const noexcept
{
  const uint64_t uKeyHash = HashKey(_svKey);
  if (uKeyHash == 0ull)
  {
    return false;
  }

  const auto itEntry = m_dctEntries.find(uKeyHash);
  return (itEntry != m_dctEntries.end()) && (itEntry->second.m_sKeyName == _svKey);
}

bool CPersistentGameStore::RemoveKey(std::string_view _svKey) noexcept
{
  const uint64_t uKeyHash = HashKey(_svKey);
  if (uKeyHash == 0ull)
  {
    return false;
  }

  const auto itEntry = m_dctEntries.find(uKeyHash);
  if (itEntry == m_dctEntries.end() || itEntry->second.m_sKeyName != _svKey)
  {
    return false;
  }

  m_dctEntries.erase(itEntry);
  return true;
}

bool CGameStateMachine::RegisterState(IGameState* _pState)
{
  if (_pState == nullptr)
  {
    return false;
  }

  const EGameStateId eStateId = _pState->GetStateId();
  if (eStateId == EGameStateId::None)
  {
    return false;
  }

  if (FindState(eStateId) != nullptr)
  {
    return false;
  }

  m_vctRegisteredStates.push_back(_pState);
  return true;
}

bool CGameStateMachine::UnregisterState(EGameStateId _eStateId) noexcept
{
  if (_eStateId == EGameStateId::None)
  {
    return false;
  }

  const auto itFound = std::find_if(
      m_vctRegisteredStates.begin(),
      m_vctRegisteredStates.end(),
      [_eStateId](const IGameState* _pState) noexcept
      {
        return (_pState != nullptr) && (_pState->GetStateId() == _eStateId);
      });

  if (itFound == m_vctRegisteredStates.end())
  {
    return false;
  }

  m_vctRegisteredStates.erase(itFound);
  m_vctStateStack.erase(
      std::remove(m_vctStateStack.begin(), m_vctStateStack.end(), _eStateId),
      m_vctStateStack.end());
  return true;
}

void CGameStateMachine::ClearStates(const SGameRuntimeContext* _pCtx) noexcept
{
  if (_pCtx != nullptr)
  {
    while (!m_vctStateStack.empty())
    {
      const EGameStateId eTopId = m_vctStateStack.back();
      m_vctStateStack.pop_back();
      if (IGameState* pState = FindState(eTopId))
      {
        pState->OnExit(*_pCtx, EGameStateId::None);
      }
    }

    SyncInputContextForState(*_pCtx, EGameStateId::None);
  }
  else
  {
    m_vctStateStack.clear();
  }

  m_vctRegisteredStates.clear();
  m_ePendingOp = EPendingOp::None;
  m_ePendingTarget = EGameStateId::None;
}

void CGameStateMachine::RequestTransition(EGameStateId _eTargetState) noexcept
{
  m_ePendingOp = EPendingOp::ReplaceAll;
  m_ePendingTarget = _eTargetState;
}

void CGameStateMachine::PushOverlayState(EGameStateId _eOverlayState) noexcept
{
  m_ePendingOp = EPendingOp::PushOverlay;
  m_ePendingTarget = _eOverlayState;
}

void CGameStateMachine::PopOverlayState() noexcept
{
  m_ePendingOp = EPendingOp::PopOverlay;
  m_ePendingTarget = EGameStateId::None;
}

bool CGameStateMachine::ApplyPendingTransitions(const SGameRuntimeContext& _roCtx)
{
  if (m_ePendingOp == EPendingOp::None)
  {
    return false;
  }

  const EPendingOp eOp = m_ePendingOp;
  const EGameStateId eTarget = m_ePendingTarget;
  m_ePendingOp = EPendingOp::None;
  m_ePendingTarget = EGameStateId::None;

  switch (eOp)
  {
    case EPendingOp::ReplaceAll:
    {
      IGameState* pTargetState = nullptr;
      if (eTarget != EGameStateId::None)
      {
        pTargetState = FindState(eTarget);
        if (pTargetState == nullptr)
        {
          return false;
        }
      }

      const EGameStateId ePrevActive = GetActiveStateId();
      while (!m_vctStateStack.empty())
      {
        const EGameStateId eTopId = m_vctStateStack.back();
        m_vctStateStack.pop_back();
        if (IGameState* pTopState = FindState(eTopId))
        {
          pTopState->OnExit(_roCtx, eTarget);
        }
      }

      if (eTarget != EGameStateId::None)
      {
        m_vctStateStack.push_back(eTarget);
        SyncInputContextForState(_roCtx, eTarget);
        pTargetState->OnEnter(_roCtx, ePrevActive);
      }
      else
      {
        SyncInputContextForState(_roCtx, EGameStateId::None);
      }

      ++m_uTransitionCount;
      return true;
    }

    case EPendingOp::PushOverlay:
    {
      if (eTarget == EGameStateId::None || GetActiveStateId() == eTarget)
      {
        return false;
      }

      IGameState* pOverlayState = FindState(eTarget);
      if (pOverlayState == nullptr)
      {
        return false;
      }

      const EGameStateId ePrevActive = GetActiveStateId();
      m_vctStateStack.push_back(eTarget);
      SyncInputContextForState(_roCtx, eTarget);
      pOverlayState->OnEnter(_roCtx, ePrevActive);
      ++m_uTransitionCount;
      return true;
    }

    case EPendingOp::PopOverlay:
    {
      if (m_vctStateStack.size() <= 1u)
      {
        return false;
      }

      const EGameStateId eTopId = m_vctStateStack.back();
      const EGameStateId eNextId = m_vctStateStack[m_vctStateStack.size() - 2u];
      m_vctStateStack.pop_back();

      if (IGameState* pTopState = FindState(eTopId))
      {
        pTopState->OnExit(_roCtx, eNextId);
      }

      SyncInputContextForState(_roCtx, eNextId);
      ++m_uTransitionCount;
      return true;
    }

    case EPendingOp::None:
    default:
      return false;
  }
}

void CGameStateMachine::FixedUpdate(const SGameRuntimeContext& _roCtx, float _fFixedDeltaSeconds)
{
  const EGameStateId eActiveId = GetActiveStateId();
  if (IGameState* pActive = FindState(eActiveId))
  {
    pActive->OnFixedUpdate(_roCtx, _fFixedDeltaSeconds);
  }
}

void CGameStateMachine::Update(const SGameRuntimeContext& _roCtx, float _fDeltaSeconds)
{
  (void)ApplyPendingTransitions(_roCtx);

  const EGameStateId eActiveId = GetActiveStateId();
  if (IGameState* pActive = FindState(eActiveId))
  {
    pActive->OnUpdate(_roCtx, _fDeltaSeconds);
  }
}

void CGameStateMachine::RenderUI(const SGameRuntimeContext& _roCtx)
{
  for (EGameStateId eStateId : m_vctStateStack)
  {
    if (IGameState* pState = FindState(eStateId))
    {
      pState->OnRenderUI(_roCtx);
    }
  }
}

EGameStateId CGameStateMachine::GetActiveStateId() const noexcept
{
  return m_vctStateStack.empty() ? EGameStateId::None : m_vctStateStack.back();
}

EGameStateId CGameStateMachine::GetBaseStateId() const noexcept
{
  return m_vctStateStack.empty() ? EGameStateId::None : m_vctStateStack.front();
}

void CGameStateMachine::SyncInputContextForState(
    const SGameRuntimeContext& _roCtx,
    EGameStateId _eStateId) noexcept
{
  if (!m_bAutoSyncInputContexts ||
      _roCtx.m_pInputSystem == nullptr ||
      !_roCtx.m_pInputSystem->IsInitialized())
  {
    return;
  }

  input::CInputSystem& rInput = *_roCtx.m_pInputSystem;
  (void)rInput.PopContext(input::kContextPaused);
  (void)rInput.PopContext(input::kContextMenu);
  (void)rInput.PopContext(input::kContextGameplay);

  switch (_eStateId)
  {
    case EGameStateId::Menu:
    case EGameStateId::GameOver:
      (void)rInput.PushContext(input::kContextMenu);
      break;

    case EGameStateId::Gameplay:
      (void)rInput.PushContext(input::kContextGameplay);
      break;

    case EGameStateId::Paused:
      (void)rInput.PushContext(input::kContextPaused);
      break;

    case EGameStateId::Loading:
    case EGameStateId::None:
    default:
      break;
  }
}

IGameState* CGameStateMachine::FindState(EGameStateId _eStateId) const noexcept
{
  if (_eStateId == EGameStateId::None)
  {
    return nullptr;
  }

  for (IGameState* pState : m_vctRegisteredStates)
  {
    if (pState != nullptr && pState->GetStateId() == _eStateId)
    {
      return pState;
    }
  }

  return nullptr;
}

} // namespace game
