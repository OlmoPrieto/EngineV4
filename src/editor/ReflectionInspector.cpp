#include "editor/ReflectionInspector.h"

#include "core/containers/Handle.h"
#include "editor/EditorContext.h"
#include "scene/Transform.h"

#include <cctype>
#include <cinttypes>
#include <cstdio>
#include <cstring>

namespace editor::reflection
{

namespace
{

bool IsUpperAscii(char _cCh) noexcept
{
  return (_cCh >= 'A' && _cCh <= 'Z');
}

bool IsLowerAscii(char _cCh) noexcept
{
  return (_cCh >= 'a' && _cCh <= 'z');
}

bool IsDigitAscii(char _cCh) noexcept
{
  return (_cCh >= '0' && _cCh <= '9');
}

} // namespace

void* GetFieldPtr(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField) noexcept
{
  if (_pComponentData == nullptr || _rField.m_uSize == 0u)
  {
    return nullptr;
  }
  if (_rField.m_uOffset > _uComponentSize || _rField.m_uSize > (_uComponentSize - _rField.m_uOffset))
  {
    return nullptr;
  }
  return static_cast<uint8_t*>(_pComponentData) + _rField.m_uOffset;
}

const void* GetFieldPtr(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField) noexcept
{
  if (_pComponentData == nullptr || _rField.m_uSize == 0u)
  {
    return nullptr;
  }
  if (_rField.m_uOffset > _uComponentSize || _rField.m_uSize > (_uComponentSize - _rField.m_uOffset))
  {
    return nullptr;
  }
  return static_cast<const uint8_t*>(_pComponentData) + _rField.m_uOffset;
}

std::string FormatFieldLabel(const char* _szRawFieldName)
{
  if (_szRawFieldName == nullptr || _szRawFieldName[0] == '\0')
  {
    return "Field";
  }

  const char* pCursor = _szRawFieldName;

  // Strip "m_" member prefix.
  if (pCursor[0] == 'm' && pCursor[1] == '_')
  {
    pCursor += 2;
  }

  // Strip engine Hungarian type prefixes when followed by an uppercase identifier start
  // (e.g. v2, v3, v4, m4, ac, q, f, i, u, b, h, s, e, o, p).
  const size_t uRemain = std::strlen(pCursor);
  if (uRemain >= 3u && IsUpperAscii(pCursor[2]))
  {
    const bool bTwoCharPrefix =
        (pCursor[0] == 'v' && (pCursor[1] == '2' || pCursor[1] == '3' || pCursor[1] == '4')) ||
        (pCursor[0] == 'm' && pCursor[1] == '4') ||
        (pCursor[0] == 'a' && (pCursor[1] == 'c' || pCursor[1] == 'f' || pCursor[1] == 'i' || pCursor[1] == 'u'));
    if (bTwoCharPrefix)
    {
      pCursor += 2;
    }
  }
  else if (uRemain >= 2u && IsUpperAscii(pCursor[1]))
  {
    const char cFirst = pCursor[0];
    if (cFirst == 'f' || cFirst == 'i' || cFirst == 'u' || cFirst == 'b' || cFirst == 'h' ||
        cFirst == 'q' || cFirst == 's' || cFirst == 'e' || cFirst == 'o' || cFirst == 'p' ||
        cFirst == 'd' || cFirst == 'c')
    {
      pCursor += 1;
    }
  }

  if (pCursor[0] == '\0')
  {
    return std::string(_szRawFieldName);
  }

  std::string sResult;
  sResult.reserve(std::strlen(pCursor) + 8u);
  for (size_t uIdx = 0u; pCursor[uIdx] != '\0'; ++uIdx)
  {
    const char cCur = pCursor[uIdx];
    if (cCur == '_')
    {
      if (!sResult.empty() && sResult.back() != ' ')
      {
        sResult.push_back(' ');
      }
      continue;
    }

    if (uIdx > 0u && IsUpperAscii(cCur))
    {
      const char cPrev = pCursor[uIdx - 1u];
      const char cNext = pCursor[uIdx + 1u];
      if (IsLowerAscii(cPrev) || IsDigitAscii(cPrev) ||
          (IsUpperAscii(cPrev) && cNext != '\0' && IsLowerAscii(cNext)))
      {
        if (!sResult.empty() && sResult.back() != ' ')
        {
          sResult.push_back(' ');
        }
      }
    }

    if (sResult.empty() && IsLowerAscii(cCur))
    {
      sResult.push_back(static_cast<char>(cCur - 'a' + 'A'));
    }
    else
    {
      sResult.push_back(cCur);
    }
  }

  return sResult.empty() ? std::string(_szRawFieldName) : sResult;
}

bool IsFieldReadOnly(
    const ecs::ComponentDescriptor& /*_rCompDesc*/,
    const ecs::FieldDescriptor& _rField) noexcept
{
  switch (_rField.m_eType)
  {
  case ecs::EFieldType::Mat4:
  case ecs::EFieldType::Entity:
  case ecs::EFieldType::Handle32:
  case ecs::EFieldType::AssetId64:
  case ecs::EFieldType::Custom:
    return true;
  case ecs::EFieldType::Bool:
  case ecs::EFieldType::Int32:
  case ecs::EFieldType::UInt32:
  case ecs::EFieldType::Float:
  case ecs::EFieldType::Vec2:
  case ecs::EFieldType::Vec3:
  case ecs::EFieldType::Vec4:
  case ecs::EFieldType::Quat:
  case ecs::EFieldType::FixedString:
  case ecs::EFieldType::String:
    return false;
  }
  return true;
}

std::string FormatFieldValue(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const ecs::CRegistry* _pRegistry)
{
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return "<invalid>";
  }

  char acBuf[128];
  switch (_rField.m_eType)
  {
  case ecs::EFieldType::Bool:
  {
    bool bVal = false;
    if (TryReadFieldBool(_pComponentData, _uComponentSize, _rField, bVal))
    {
      return bVal ? "true" : "false";
    }
    break;
  }
  case ecs::EFieldType::Int32:
  {
    int32_t iVal = 0;
    if (TryReadFieldInt32(_pComponentData, _uComponentSize, _rField, iVal))
    {
      std::snprintf(acBuf, sizeof(acBuf), "%" PRId32, iVal);
      return std::string(acBuf);
    }
    break;
  }
  case ecs::EFieldType::UInt32:
  {
    uint32_t uVal = 0u;
    if (TryReadFieldUInt32(_pComponentData, _uComponentSize, _rField, uVal))
    {
      std::snprintf(acBuf, sizeof(acBuf), "%" PRIu32, uVal);
      return std::string(acBuf);
    }
    break;
  }
  case ecs::EFieldType::Float:
  {
    float fVal = 0.0f;
    if (TryReadFieldFloat(_pComponentData, _uComponentSize, _rField, fVal))
    {
      std::snprintf(acBuf, sizeof(acBuf), "%.3f", static_cast<double>(fVal));
      return std::string(acBuf);
    }
    break;
  }
  case ecs::EFieldType::Vec2:
  {
    core::math::Vec2 v2Val{};
    if (TryReadFieldVec2(_pComponentData, _uComponentSize, _rField, v2Val))
    {
      std::snprintf(acBuf, sizeof(acBuf), "(%.3f, %.3f)",
                    static_cast<double>(v2Val.m_fX), static_cast<double>(v2Val.m_fY));
      return std::string(acBuf);
    }
    break;
  }
  case ecs::EFieldType::Vec3:
  {
    core::math::Vec3 v3Val{};
    if (TryReadFieldVec3(_pComponentData, _uComponentSize, _rField, v3Val))
    {
      std::snprintf(acBuf, sizeof(acBuf), "(%.3f, %.3f, %.3f)",
                    static_cast<double>(v3Val.m_fX),
                    static_cast<double>(v3Val.m_fY),
                    static_cast<double>(v3Val.m_fZ));
      return std::string(acBuf);
    }
    break;
  }
  case ecs::EFieldType::Vec4:
  {
    core::math::Vec4 v4Val{};
    if (TryReadFieldVec4(_pComponentData, _uComponentSize, _rField, v4Val))
    {
      std::snprintf(acBuf, sizeof(acBuf), "(%.3f, %.3f, %.3f, %.3f)",
                    static_cast<double>(v4Val.m_fX),
                    static_cast<double>(v4Val.m_fY),
                    static_cast<double>(v4Val.m_fZ),
                    static_cast<double>(v4Val.m_fW));
      return std::string(acBuf);
    }
    break;
  }
  case ecs::EFieldType::Quat:
  {
    core::math::Quat qVal{};
    if (TryReadFieldQuat(_pComponentData, _uComponentSize, _rField, qVal))
    {
      std::snprintf(acBuf, sizeof(acBuf), "(%.3f, %.3f, %.3f, %.3f)",
                    static_cast<double>(qVal.m_fX),
                    static_cast<double>(qVal.m_fY),
                    static_cast<double>(qVal.m_fZ),
                    static_cast<double>(qVal.m_fW));
      return std::string(acBuf);
    }
    break;
  }
  case ecs::EFieldType::Mat4:
  {
    return "Mat4 (4x4)";
  }
  case ecs::EFieldType::Entity:
  {
    ecs::Entity hEntity = ecs::Entity::Invalid();
    if (TryReadFieldEntity(_pComponentData, _uComponentSize, _rField, hEntity))
    {
      if (!hEntity.IsValid())
      {
        return "None";
      }
      if (_pRegistry != nullptr && _pRegistry->IsAlive(hEntity))
      {
        const std::string sLabel = FormatEntityLabel(*_pRegistry, hEntity);
        std::snprintf(acBuf, sizeof(acBuf), "%s (#%u, g%u)", sLabel.c_str(), hEntity.Index(), hEntity.Generation());
        return std::string(acBuf);
      }
      std::snprintf(acBuf, sizeof(acBuf), "Entity #%u (g%u)", hEntity.Index(), hEntity.Generation());
      return std::string(acBuf);
    }
    break;
  }
  case ecs::EFieldType::Handle32:
  {
    if (_rField.m_uSize == sizeof(core::containers::RawHandle))
    {
      core::containers::RawHandle oRaw{};
      std::memcpy(&oRaw, pPtr, sizeof(oRaw));
      if (!oRaw.IsValid())
      {
        return "Invalid";
      }
      std::snprintf(acBuf, sizeof(acBuf), "#%u (g%u)", oRaw.Index(), oRaw.Generation());
      return std::string(acBuf);
    }
    break;
  }
  case ecs::EFieldType::AssetId64:
  {
    if (_rField.m_uSize == sizeof(uint64_t))
    {
      uint64_t uAssetId = 0ull;
      std::memcpy(&uAssetId, pPtr, sizeof(uAssetId));
      if (uAssetId == 0ull)
      {
        return "None (0x0)";
      }
      std::snprintf(acBuf, sizeof(acBuf), "0x%016" PRIX64, uAssetId);
      return std::string(acBuf);
    }
    break;
  }
  case ecs::EFieldType::FixedString:
  case ecs::EFieldType::String:
  {
    std::string sVal;
    if (TryReadFieldString(_pComponentData, _uComponentSize, _rField, sVal))
    {
      return sVal;
    }
    break;
  }
  case ecs::EFieldType::Custom:
  {
    if (_rField.m_uSize == sizeof(uint8_t))
    {
      uint8_t uVal = 0u;
      std::memcpy(&uVal, pPtr, sizeof(uVal));
      std::snprintf(acBuf, sizeof(acBuf), "%u (0x%02X)", static_cast<unsigned>(uVal), static_cast<unsigned>(uVal));
      return std::string(acBuf);
    }
    if (_rField.m_uSize == sizeof(uint16_t))
    {
      uint16_t uVal = 0u;
      std::memcpy(&uVal, pPtr, sizeof(uVal));
      std::snprintf(acBuf, sizeof(acBuf), "%u", static_cast<unsigned>(uVal));
      return std::string(acBuf);
    }
    if (_rField.m_uSize == sizeof(uint32_t))
    {
      uint32_t uVal = 0u;
      std::memcpy(&uVal, pPtr, sizeof(uVal));
      std::snprintf(acBuf, sizeof(acBuf), "0x%08" PRIX32, uVal);
      return std::string(acBuf);
    }
    std::snprintf(acBuf, sizeof(acBuf), "<custom %u bytes>", _rField.m_uSize);
    return std::string(acBuf);
  }
  }

  return "<unsupported>";
}

bool TryReadFieldBool(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    bool& _rbOutValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Bool || _rField.m_uSize != sizeof(bool))
  {
    return false;
  }
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(&_rbOutValue, pPtr, sizeof(bool));
  return true;
}

bool TryWriteFieldBool(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    bool _bValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Bool || _rField.m_uSize != sizeof(bool))
  {
    return false;
  }
  void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(pPtr, &_bValue, sizeof(bool));
  return true;
}

bool TryReadFieldInt32(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    int32_t& _riOutValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Int32 || _rField.m_uSize != sizeof(int32_t))
  {
    return false;
  }
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(&_riOutValue, pPtr, sizeof(int32_t));
  return true;
}

bool TryWriteFieldInt32(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    int32_t _iValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Int32 || _rField.m_uSize != sizeof(int32_t))
  {
    return false;
  }
  void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(pPtr, &_iValue, sizeof(int32_t));
  return true;
}

bool TryReadFieldUInt32(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    uint32_t& _ruOutValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::UInt32 || _rField.m_uSize != sizeof(uint32_t))
  {
    return false;
  }
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(&_ruOutValue, pPtr, sizeof(uint32_t));
  return true;
}

bool TryWriteFieldUInt32(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    uint32_t _uValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::UInt32 || _rField.m_uSize != sizeof(uint32_t))
  {
    return false;
  }
  void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(pPtr, &_uValue, sizeof(uint32_t));
  return true;
}

bool TryReadFieldFloat(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    float& _rfOutValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Float || _rField.m_uSize != sizeof(float))
  {
    return false;
  }
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(&_rfOutValue, pPtr, sizeof(float));
  return true;
}

bool TryWriteFieldFloat(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    float _fValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Float || _rField.m_uSize != sizeof(float))
  {
    return false;
  }
  void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(pPtr, &_fValue, sizeof(float));
  return true;
}

bool TryReadFieldVec2(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    core::math::Vec2& _rv2OutValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Vec2 || _rField.m_uSize != sizeof(core::math::Vec2))
  {
    return false;
  }
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(&_rv2OutValue, pPtr, sizeof(core::math::Vec2));
  return true;
}

bool TryWriteFieldVec2(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const core::math::Vec2& _v2Value) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Vec2 || _rField.m_uSize != sizeof(core::math::Vec2))
  {
    return false;
  }
  void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(pPtr, &_v2Value, sizeof(core::math::Vec2));
  return true;
}

bool TryReadFieldVec3(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    core::math::Vec3& _rv3OutValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Vec3 || _rField.m_uSize != sizeof(core::math::Vec3))
  {
    return false;
  }
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(&_rv3OutValue, pPtr, sizeof(core::math::Vec3));
  return true;
}

bool TryWriteFieldVec3(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const core::math::Vec3& _v3Value) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Vec3 || _rField.m_uSize != sizeof(core::math::Vec3))
  {
    return false;
  }
  void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(pPtr, &_v3Value, sizeof(core::math::Vec3));
  return true;
}

bool TryReadFieldVec4(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    core::math::Vec4& _rv4OutValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Vec4 || _rField.m_uSize != sizeof(core::math::Vec4))
  {
    return false;
  }
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(&_rv4OutValue, pPtr, sizeof(core::math::Vec4));
  return true;
}

bool TryWriteFieldVec4(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const core::math::Vec4& _v4Value) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Vec4 || _rField.m_uSize != sizeof(core::math::Vec4))
  {
    return false;
  }
  void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(pPtr, &_v4Value, sizeof(core::math::Vec4));
  return true;
}

bool TryReadFieldQuat(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    core::math::Quat& _rqOutValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Quat || _rField.m_uSize != sizeof(core::math::Quat))
  {
    return false;
  }
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(&_rqOutValue, pPtr, sizeof(core::math::Quat));
  return true;
}

bool TryWriteFieldQuat(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const core::math::Quat& _qValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Quat || _rField.m_uSize != sizeof(core::math::Quat))
  {
    return false;
  }
  void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  const core::math::Quat qNorm = _qValue.Normalize();
  std::memcpy(pPtr, &qNorm, sizeof(core::math::Quat));
  return true;
}

bool TryReadFieldMat4(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    core::math::Mat4& _rm4OutValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Mat4 || _rField.m_uSize != sizeof(core::math::Mat4))
  {
    return false;
  }
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(&_rm4OutValue, pPtr, sizeof(core::math::Mat4));
  return true;
}

bool TryReadFieldEntity(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    ecs::Entity& _rhOutValue) noexcept
{
  if (_rField.m_eType != ecs::EFieldType::Entity || _rField.m_uSize != sizeof(ecs::Entity))
  {
    return false;
  }
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }
  std::memcpy(&_rhOutValue, pPtr, sizeof(ecs::Entity));
  return true;
}

bool TryReadFieldString(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    std::string& _rsOutValue)
{
  const void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }

  if (_rField.m_eType == ecs::EFieldType::FixedString)
  {
    const char* pChars = static_cast<const char*>(pPtr);
    size_t uLen = 0u;
    while (uLen < _rField.m_uSize && pChars[uLen] != '\0')
    {
      ++uLen;
    }
    _rsOutValue.assign(pChars, uLen);
    return true;
  }

  if (_rField.m_eType == ecs::EFieldType::String && _rField.m_uSize == sizeof(std::string))
  {
    _rsOutValue = *static_cast<const std::string*>(pPtr);
    return true;
  }

  return false;
}

bool TryWriteFieldString(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const char* _szValue)
{
  void* pPtr = GetFieldPtr(_pComponentData, _uComponentSize, _rField);
  if (pPtr == nullptr)
  {
    return false;
  }

  const char* szSafe = (_szValue != nullptr) ? _szValue : "";

  if (_rField.m_eType == ecs::EFieldType::FixedString)
  {
    char* pChars = static_cast<char*>(pPtr);
    size_t uLen = std::strlen(szSafe);
    if (uLen >= _rField.m_uSize)
    {
      uLen = _rField.m_uSize - 1u;
    }
    if (uLen > 0u)
    {
      std::memcpy(pChars, szSafe, uLen);
    }
    pChars[uLen] = '\0';
    return true;
  }

  if (_rField.m_eType == ecs::EFieldType::String && _rField.m_uSize == sizeof(std::string))
  {
    *static_cast<std::string*>(pPtr) = szSafe;
    return true;
  }

  return false;
}

void OnComponentEdited(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    ecs::ComponentTypeId _uTypeId) noexcept
{
  if (!_rRegistry.IsAlive(_hEntity))
  {
    return;
  }

  if (_uTypeId == ecs::ComponentType<scene::Transform>::Id())
  {
    scene::CTransformHierarchy::MarkDirty(_rRegistry, _hEntity, scene::ETransformDirtyFlags::All);
  }
}

} // namespace editor::reflection
