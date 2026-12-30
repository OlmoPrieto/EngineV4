#include "psy/VfxBlackboard.h"

#include <cstring>

namespace psy
{

namespace
{

inline constexpr uint32_t kMaxParentChainDepth = 32u;

[[nodiscard]] uint32_t FloatToBits(float _fValue) noexcept
{
  uint32_t uBits = 0u;
  std::memcpy(&uBits, &_fValue, sizeof(uint32_t));
  return uBits;
}

[[nodiscard]] float BitsToFloat(uint32_t _uBits) noexcept
{
  float fValue = 0.0f;
  std::memcpy(&fValue, &_uBits, sizeof(float));
  return fValue;
}

} // namespace

int32_t CVfxBlackboard::FindLocalIndex(ParamId _uId) const noexcept
{
  if (_uId == kInvalidParamId)
  {
    return -1;
  }

  for (uint32_t uIdx = 0u; uIdx < m_uCount; ++uIdx)
  {
    if (m_aoEntries[uIdx].m_uId == _uId)
    {
      return static_cast<int32_t>(uIdx);
    }
  }

  return -1;
}

SBlackboardEntry* CVfxBlackboard::AcquireSlot(ParamId _uId, EBlackboardValueType _eType) noexcept
{
  if (_uId == kInvalidParamId)
  {
    return nullptr;
  }

  const int32_t iExisting = FindLocalIndex(_uId);
  if (iExisting >= 0)
  {
    SBlackboardEntry& roEntry = m_aoEntries[iExisting];
    roEntry.m_eType = _eType;
    roEntry.m_auBits[0] = 0u;
    roEntry.m_auBits[1] = 0u;
    roEntry.m_auBits[2] = 0u;
    roEntry.m_auBits[3] = 0u;
    return &roEntry;
  }

  if (m_uCount >= kCapacity)
  {
    return nullptr;
  }

  SBlackboardEntry& roEntry = m_aoEntries[m_uCount++];
  roEntry = SBlackboardEntry{};
  roEntry.m_uId = _uId;
  roEntry.m_eType = _eType;
  return &roEntry;
}

bool CVfxBlackboard::SetFloat(ParamId _uId, float _fValue) noexcept
{
  SBlackboardEntry* pEntry = AcquireSlot(_uId, EBlackboardValueType::Float);
  if (pEntry == nullptr)
  {
    return false;
  }

  pEntry->m_auBits[0] = FloatToBits(_fValue);
  return true;
}

bool CVfxBlackboard::SetVec2(ParamId _uId, const core::math::Vec2& _rv2Value) noexcept
{
  SBlackboardEntry* pEntry = AcquireSlot(_uId, EBlackboardValueType::Vec2);
  if (pEntry == nullptr)
  {
    return false;
  }

  pEntry->m_auBits[0] = FloatToBits(_rv2Value.m_fX);
  pEntry->m_auBits[1] = FloatToBits(_rv2Value.m_fY);
  return true;
}

bool CVfxBlackboard::SetVec3(ParamId _uId, const core::math::Vec3& _rv3Value) noexcept
{
  SBlackboardEntry* pEntry = AcquireSlot(_uId, EBlackboardValueType::Vec3);
  if (pEntry == nullptr)
  {
    return false;
  }

  pEntry->m_auBits[0] = FloatToBits(_rv3Value.m_fX);
  pEntry->m_auBits[1] = FloatToBits(_rv3Value.m_fY);
  pEntry->m_auBits[2] = FloatToBits(_rv3Value.m_fZ);
  return true;
}

bool CVfxBlackboard::SetVec4(ParamId _uId, const core::math::Vec4& _rv4Value) noexcept
{
  SBlackboardEntry* pEntry = AcquireSlot(_uId, EBlackboardValueType::Vec4);
  if (pEntry == nullptr)
  {
    return false;
  }

  pEntry->m_auBits[0] = FloatToBits(_rv4Value.m_fX);
  pEntry->m_auBits[1] = FloatToBits(_rv4Value.m_fY);
  pEntry->m_auBits[2] = FloatToBits(_rv4Value.m_fZ);
  pEntry->m_auBits[3] = FloatToBits(_rv4Value.m_fW);
  return true;
}

bool CVfxBlackboard::SetUInt(ParamId _uId, uint32_t _uValue) noexcept
{
  SBlackboardEntry* pEntry = AcquireSlot(_uId, EBlackboardValueType::UInt32);
  if (pEntry == nullptr)
  {
    return false;
  }

  pEntry->m_auBits[0] = _uValue;
  return true;
}

bool CVfxBlackboard::Remove(ParamId _uId) noexcept
{
  const int32_t iIdx = FindLocalIndex(_uId);
  if (iIdx < 0)
  {
    return false;
  }

  const uint32_t uIdx = static_cast<uint32_t>(iIdx);
  const uint32_t uLast = m_uCount - 1u;
  if (uIdx != uLast)
  {
    m_aoEntries[uIdx] = m_aoEntries[uLast];
  }
  --m_uCount;
  return true;
}

const SBlackboardEntry* CVfxBlackboard::FindEntry(ParamId _uId, bool _bSearchParent) const noexcept
{
  if (_uId == kInvalidParamId)
  {
    return nullptr;
  }

  const CVfxBlackboard* pCurrent = this;
  uint32_t uDepth = 0u;
  while ((pCurrent != nullptr) && (uDepth < kMaxParentChainDepth))
  {
    const int32_t iIdx = pCurrent->FindLocalIndex(_uId);
    if (iIdx >= 0)
    {
      return &pCurrent->m_aoEntries[iIdx];
    }

    if (!_bSearchParent)
    {
      break;
    }

    pCurrent = pCurrent->m_pParent;
    ++uDepth;
  }

  return nullptr;
}

bool CVfxBlackboard::Has(ParamId _uId, bool _bSearchParent) const noexcept
{
  return FindEntry(_uId, _bSearchParent) != nullptr;
}

bool CVfxBlackboard::TryGetFloat(ParamId _uId, float& _rfOutValue) const noexcept
{
  const SBlackboardEntry* pEntry = FindEntry(_uId, true);
  if ((pEntry == nullptr) || (pEntry->m_eType != EBlackboardValueType::Float))
  {
    return false;
  }

  _rfOutValue = BitsToFloat(pEntry->m_auBits[0]);
  return true;
}

bool CVfxBlackboard::TryGetVec2(ParamId _uId, core::math::Vec2& _rv2OutValue) const noexcept
{
  const SBlackboardEntry* pEntry = FindEntry(_uId, true);
  if ((pEntry == nullptr) || (pEntry->m_eType != EBlackboardValueType::Vec2))
  {
    return false;
  }

  _rv2OutValue.m_fX = BitsToFloat(pEntry->m_auBits[0]);
  _rv2OutValue.m_fY = BitsToFloat(pEntry->m_auBits[1]);
  return true;
}

bool CVfxBlackboard::TryGetVec3(ParamId _uId, core::math::Vec3& _rv3OutValue) const noexcept
{
  const SBlackboardEntry* pEntry = FindEntry(_uId, true);
  if ((pEntry == nullptr) || (pEntry->m_eType != EBlackboardValueType::Vec3))
  {
    return false;
  }

  _rv3OutValue.m_fX = BitsToFloat(pEntry->m_auBits[0]);
  _rv3OutValue.m_fY = BitsToFloat(pEntry->m_auBits[1]);
  _rv3OutValue.m_fZ = BitsToFloat(pEntry->m_auBits[2]);
  return true;
}

bool CVfxBlackboard::TryGetVec4(ParamId _uId, core::math::Vec4& _rv4OutValue) const noexcept
{
  const SBlackboardEntry* pEntry = FindEntry(_uId, true);
  if ((pEntry == nullptr) || (pEntry->m_eType != EBlackboardValueType::Vec4))
  {
    return false;
  }

  _rv4OutValue.m_fX = BitsToFloat(pEntry->m_auBits[0]);
  _rv4OutValue.m_fY = BitsToFloat(pEntry->m_auBits[1]);
  _rv4OutValue.m_fZ = BitsToFloat(pEntry->m_auBits[2]);
  _rv4OutValue.m_fW = BitsToFloat(pEntry->m_auBits[3]);
  return true;
}

bool CVfxBlackboard::TryGetUInt(ParamId _uId, uint32_t& _ruOutValue) const noexcept
{
  const SBlackboardEntry* pEntry = FindEntry(_uId, true);
  if ((pEntry == nullptr) || (pEntry->m_eType != EBlackboardValueType::UInt32))
  {
    return false;
  }

  _ruOutValue = pEntry->m_auBits[0];
  return true;
}

float CVfxBlackboard::GetFloat(ParamId _uId, float _fFallback) const noexcept
{
  float fValue = _fFallback;
  if (TryGetFloat(_uId, fValue))
  {
    return fValue;
  }
  return _fFallback;
}

core::math::Vec2 CVfxBlackboard::GetVec2(
    ParamId _uId,
    const core::math::Vec2& _rv2Fallback) const noexcept
{
  core::math::Vec2 v2Value = _rv2Fallback;
  if (TryGetVec2(_uId, v2Value))
  {
    return v2Value;
  }
  return _rv2Fallback;
}

core::math::Vec3 CVfxBlackboard::GetVec3(
    ParamId _uId,
    const core::math::Vec3& _rv3Fallback) const noexcept
{
  core::math::Vec3 v3Value = _rv3Fallback;
  if (TryGetVec3(_uId, v3Value))
  {
    return v3Value;
  }
  return _rv3Fallback;
}

core::math::Vec4 CVfxBlackboard::GetVec4(
    ParamId _uId,
    const core::math::Vec4& _rv4Fallback) const noexcept
{
  core::math::Vec4 v4Value = _rv4Fallback;
  if (TryGetVec4(_uId, v4Value))
  {
    return v4Value;
  }
  return _rv4Fallback;
}

uint32_t CVfxBlackboard::GetUInt(ParamId _uId, uint32_t _uFallback) const noexcept
{
  uint32_t uValue = _uFallback;
  if (TryGetUInt(_uId, uValue))
  {
    return uValue;
  }
  return _uFallback;
}

} // namespace psy
