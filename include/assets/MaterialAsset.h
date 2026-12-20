#pragma once

#include "assets/AssetTypes.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "scene/SceneHandles.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace assets
{

// Sentinel matching render::kInvalidBindlessIndex (0xFFFFFFFFu) without coupling
// engine_core asset headers to backend RHI headers.
inline constexpr uint32_t kInvalidBindlessIndex = 0xFFFFFFFFu;

// Current supported version of the custom .mat JSON schema.
inline constexpr uint32_t kMaterialSchemaVersion = 1u;

// Surface transparency mode for PBR materials (matches glTF 2.0 alphaMode semantics).
enum class EMaterialAlphaMode : uint8_t
{
  Opaque = 0u,
  Mask,
  Blend
};

// Converts EMaterialAlphaMode to its canonical JSON string ("Opaque", "Mask", "Blend").
[[nodiscard]] std::string_view AlphaModeToString(EMaterialAlphaMode _eMode) noexcept;

// Parses an alpha mode string (case-insensitive ASCII: "Opaque", "Mask", "Blend").
// Returns false and leaves _rOutMode unchanged on unrecognized input.
[[nodiscard]] bool TryParseAlphaMode(std::string_view _sMode, EMaterialAlphaMode& _rOutMode) noexcept;

// Reference to a single texture map slot inside a MaterialAsset.
// Stores the normalized virtual path, its deterministic 64-bit AssetID, and the
// runtime global Bindless descriptor index (populated during GPU upload in F1-05b).
struct MaterialTextureSlot
{
  std::string m_sPath;
  AssetID m_uAssetId = kInvalidAssetID;
  uint32_t m_uBindlessIndex = kInvalidBindlessIndex;

  [[nodiscard]] bool HasTexturePath() const noexcept;
  [[nodiscard]] bool HasBindlessIndex() const noexcept;

  // Sets the texture path (normalized) and updates m_uAssetId deterministically.
  // Resets m_uBindlessIndex to kInvalidBindlessIndex.
  void SetPath(std::string_view _sVirtualPath);

  void Clear() noexcept;
};

// Custom PBR Metallic-Roughness material asset loaded from ".mat" JSON files.
//
// JSON Schema (version 1):
// {
//   "version": 1,
//   "name": "OptionalMaterialName",
//   "textures": {
//     "albedo": "textures/albedo.png",
//     "metallic": "textures/metallic.png",
//     "roughness": "textures/roughness.png",
//     "normal": "textures/normal.png",
//     "emissive": "textures/emissive.png"
//   },
//   "albedoFactor": [1.0, 1.0, 1.0, 1.0],
//   "metallicFactor": 0.0,
//   "roughnessFactor": 1.0,
//   "normalScale": 1.0,
//   "emissiveFactor": [0.0, 0.0, 0.0],
//   "alphaMode": "Opaque",
//   "alphaCutoff": 0.5,
//   "doubleSided": false
// }
struct MaterialAsset
{
  uint32_t m_uSchemaVersion = kMaterialSchemaVersion;
  std::string m_sName;

  // Texture map references and Bindless table indices.
  MaterialTextureSlot m_oAlbedoMap;
  MaterialTextureSlot m_oMetallicMap;
  MaterialTextureSlot m_oRoughnessMap;
  MaterialTextureSlot m_oNormalMap;
  MaterialTextureSlot m_oEmissiveMap;

  // PBR Metallic-Roughness scalar / color factors.
  core::math::Vec4 m_v4AlbedoFactor = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
  float m_fMetallicFactor = 0.0f;
  float m_fRoughnessFactor = 1.0f;
  float m_fNormalScale = 1.0f;
  core::math::Vec3 m_v3EmissiveFactor = core::math::Vec3::Zero();

  // Transparency & rasterization state.
  EMaterialAlphaMode m_eAlphaMode = EMaterialAlphaMode::Opaque;
  float m_fAlphaCutoff = 0.5f;
  bool m_bDoubleSided = false;

  // Resets all fields to default PBR values and clears all texture slots.
  void Reset() noexcept;

  // Validates that schema version, factors, and enum values are finite and within valid ranges.
  [[nodiscard]] bool IsValid() const noexcept;
};

} // namespace assets

// Binds assets::MaterialAsset directly to scene::MaterialHandle (scene::MaterialTag).
ASSETS_BIND_HANDLE_TAG(assets::MaterialAsset, scene::MaterialTag)
