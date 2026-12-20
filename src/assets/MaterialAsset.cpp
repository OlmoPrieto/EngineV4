#include "assets/MaterialAsset.h"

#include <cmath>

namespace assets
{

namespace
{

[[nodiscard]] char ToLowerAscii(char _cCh) noexcept
{
  if (_cCh >= 'A' && _cCh <= 'Z')
  {
    return static_cast<char>(_cCh - 'A' + 'a');
  }
  return _cCh;
}

[[nodiscard]] bool EqualsIgnoreCaseAscii(std::string_view _sA, std::string_view _sB) noexcept
{
  if (_sA.size() != _sB.size())
  {
    return false;
  }

  for (size_t uIndex = 0u; uIndex < _sA.size(); ++uIndex)
  {
    if (ToLowerAscii(_sA[uIndex]) != ToLowerAscii(_sB[uIndex]))
    {
      return false;
    }
  }

  return true;
}

[[nodiscard]] bool IsFiniteInRange(float _fValue, float _fMin, float _fMax) noexcept
{
  return std::isfinite(_fValue) && _fValue >= _fMin && _fValue <= _fMax;
}

[[nodiscard]] bool IsFiniteNonNegative(float _fValue) noexcept
{
  return std::isfinite(_fValue) && _fValue >= 0.0f;
}

} // namespace

std::string_view AlphaModeToString(EMaterialAlphaMode _eMode) noexcept
{
  switch (_eMode)
  {
    case EMaterialAlphaMode::Opaque:
      return "Opaque";
    case EMaterialAlphaMode::Mask:
      return "Mask";
    case EMaterialAlphaMode::Blend:
      return "Blend";
  }

  return "Opaque";
}

bool TryParseAlphaMode(std::string_view _sMode, EMaterialAlphaMode& _rOutMode) noexcept
{
  if (EqualsIgnoreCaseAscii(_sMode, "Opaque"))
  {
    _rOutMode = EMaterialAlphaMode::Opaque;
    return true;
  }
  if (EqualsIgnoreCaseAscii(_sMode, "Mask"))
  {
    _rOutMode = EMaterialAlphaMode::Mask;
    return true;
  }
  if (EqualsIgnoreCaseAscii(_sMode, "Blend"))
  {
    _rOutMode = EMaterialAlphaMode::Blend;
    return true;
  }

  return false;
}

bool MaterialTextureSlot::HasTexturePath() const noexcept
{
  return !m_sPath.empty();
}

bool MaterialTextureSlot::HasBindlessIndex() const noexcept
{
  return m_uBindlessIndex != kInvalidBindlessIndex;
}

void MaterialTextureSlot::SetPath(std::string_view _sVirtualPath)
{
  m_sPath = NormalizeAssetPath(_sVirtualPath);
  m_uAssetId = HashNormalizedAssetPath(m_sPath);
  m_uBindlessIndex = kInvalidBindlessIndex;
}

void MaterialTextureSlot::Clear() noexcept
{
  m_sPath.clear();
  m_uAssetId = kInvalidAssetID;
  m_uBindlessIndex = kInvalidBindlessIndex;
}

void MaterialAsset::Reset() noexcept
{
  m_uSchemaVersion = kMaterialSchemaVersion;
  m_sName.clear();

  m_oAlbedoMap.Clear();
  m_oMetallicMap.Clear();
  m_oRoughnessMap.Clear();
  m_oNormalMap.Clear();
  m_oEmissiveMap.Clear();

  m_v4AlbedoFactor = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
  m_fMetallicFactor = 0.0f;
  m_fRoughnessFactor = 1.0f;
  m_fNormalScale = 1.0f;
  m_v3EmissiveFactor = core::math::Vec3::Zero();

  m_eAlphaMode = EMaterialAlphaMode::Opaque;
  m_fAlphaCutoff = 0.5f;
  m_bDoubleSided = false;
}

bool MaterialAsset::IsValid() const noexcept
{
  if (m_uSchemaVersion != kMaterialSchemaVersion)
  {
    return false;
  }

  if (!IsFiniteNonNegative(m_v4AlbedoFactor.m_fX) ||
      !IsFiniteNonNegative(m_v4AlbedoFactor.m_fY) ||
      !IsFiniteNonNegative(m_v4AlbedoFactor.m_fZ) ||
      !IsFiniteInRange(m_v4AlbedoFactor.m_fW, 0.0f, 1.0f))
  {
    return false;
  }

  if (!IsFiniteInRange(m_fMetallicFactor, 0.0f, 1.0f) ||
      !IsFiniteInRange(m_fRoughnessFactor, 0.0f, 1.0f) ||
      !IsFiniteNonNegative(m_fNormalScale) ||
      !IsFiniteInRange(m_fAlphaCutoff, 0.0f, 1.0f))
  {
    return false;
  }

  if (!IsFiniteNonNegative(m_v3EmissiveFactor.m_fX) ||
      !IsFiniteNonNegative(m_v3EmissiveFactor.m_fY) ||
      !IsFiniteNonNegative(m_v3EmissiveFactor.m_fZ))
  {
    return false;
  }

  if (m_eAlphaMode != EMaterialAlphaMode::Opaque &&
      m_eAlphaMode != EMaterialAlphaMode::Mask &&
      m_eAlphaMode != EMaterialAlphaMode::Blend)
  {
    return false;
  }

  return true;
}

} // namespace assets
