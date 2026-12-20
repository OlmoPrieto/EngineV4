#pragma once

#include "assets/AssetLoader.h"
#include "assets/MaterialAsset.h"

#include <string>
#include <string_view>

namespace assets
{

// Modular ".mat" JSON material loader implementing IAssetLoader<MaterialAsset>.
// Backed privately by nlohmann::json (exception-free, RTTI-free).
// Also exposes direct file/string load and serialization helpers for headless tests
// and the future live .mat editor (F3-03b).
class CMaterialLoader final : public IAssetLoader<MaterialAsset>
{
public:
  CMaterialLoader() noexcept = default;
  ~CMaterialLoader() noexcept override = default;

  [[nodiscard]] bool Load(const AssetLoadContext& _rContext, MaterialAsset& _rOutMaterial) override;
  void Unload(MaterialAsset& _rMaterial) noexcept override;

  // Loads and validates a ".mat" JSON file from disk.
  // On failure, resets _rOutMaterial to defaults and optionally writes a diagnostic to _pOutError.
  [[nodiscard]] static bool LoadFromFile(
      std::string_view _sFilePath,
      MaterialAsset& _rOutMaterial,
      std::string* _pOutError = nullptr);

  // Parses and validates a ".mat" JSON document from an in-memory string.
  // On failure, resets _rOutMaterial to defaults and optionally writes a diagnostic to _pOutError.
  [[nodiscard]] static bool LoadFromJsonString(
      std::string_view _sJsonText,
      MaterialAsset& _rOutMaterial,
      std::string* _pOutError = nullptr);

  // Serializes a valid MaterialAsset to formatted JSON text (schema version 1).
  // Fails if !_rMaterial.IsValid().
  [[nodiscard]] static bool SerializeToJsonString(
      const MaterialAsset& _rMaterial,
      std::string& _rOutJsonText,
      std::string* _pOutError = nullptr);

  // Serializes a valid MaterialAsset and writes it to disk.
  [[nodiscard]] static bool SaveToFile(
      std::string_view _sFilePath,
      const MaterialAsset& _rMaterial,
      std::string* _pOutError = nullptr);
};

} // namespace assets
