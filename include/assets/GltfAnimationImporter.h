#pragma once

#include "assets/AnimationImporter.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace assets
{

// glTF 2.0 (.gltf and .glb) skeleton and animation importer backed privately by fastgltf.
// Extracts the primary skin hierarchy (preserving skin.joints[] ordering 1:1 for JOINTS_0),
// local bind TRS poses, inverse bind matrices, topological traversal order, and all
// animation clips (Step, Linear, CubicSpline TRS channels) in Right-Handed Y-Up space.
class CGltfAnimationImporter final : public ISkeletalImporter
{
public:
  CGltfAnimationImporter() noexcept = default;
  ~CGltfAnimationImporter() noexcept override = default;

  [[nodiscard]] bool ImportFile(
      std::string_view _sFilePath,
      SkeletalImportResult& _rOutResult) override;

  // Imports skeletal and animation data directly from an in-memory .gltf/.glb buffer
  // (useful for headless tests and embedded assets without touching the filesystem).
  [[nodiscard]] bool ImportFromMemory(
      const uint8_t* _pData,
      size_t _uSizeBytes,
      SkeletalImportResult& _rOutResult);
};

} // namespace assets
