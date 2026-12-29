#pragma once

#include "assets/AnimationImporter.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace assets
{

// Autodesk FBX (.fbx) skeleton and animation importer backed privately by ufbx.
// Normalizes scenes to Right-Handed Y-Up space in meters/seconds, extracts the
// primary skeleton hierarchy (from skin deformer clusters or bone nodes), local
// bind TRS poses, inverse bind matrices, topological traversal order, and all
// baked animation clips (TRS channels).
class CFbxAnimationImporter final : public ISkeletalImporter
{
public:
  CFbxAnimationImporter() noexcept = default;
  ~CFbxAnimationImporter() noexcept override = default;

  [[nodiscard]] bool ImportFile(
      std::string_view _sFilePath,
      SkeletalImportResult& _rOutResult) override;

  // Imports skeletal and animation data directly from an in-memory .fbx buffer
  // (ASCII or binary FBX; useful for headless tests and embedded assets).
  [[nodiscard]] bool ImportFromMemory(
      const uint8_t* _pData,
      size_t _uSizeBytes,
      SkeletalImportResult& _rOutResult);
};

} // namespace assets
