#pragma once

#include "assets/MeshImporter.h"

#include <string_view>

namespace assets
{

// Autodesk FBX (.fbx) geometry importer backed privately by ufbx.
// Normalizes scenes to Right-Handed Y-Up space in meters, applies node
// geometry-to-world transforms (flipping winding and tangent handedness on
// negative-determinant reflections), triangulates arbitrary polygons, splits
// submeshes by material part, deduplicates vertices, and finalizes missing
// normals, tangents, and local AABBs.
class CFbxMeshImporter final : public IMeshImporter
{
public:
  CFbxMeshImporter() noexcept = default;
  ~CFbxMeshImporter() noexcept override = default;

  [[nodiscard]] bool ImportFile(std::string_view _sFilePath, MeshAsset& _rOutMesh) override;
};

} // namespace assets
