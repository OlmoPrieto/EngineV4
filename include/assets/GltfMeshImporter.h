#pragma once

#include "assets/MeshImporter.h"

#include <string_view>

namespace assets
{

// glTF 2.0 (.gltf and .glb) geometry importer backed privately by fastgltf.
// Traverses scene node hierarchies in Right-Handed Y-Up space, applies hierarchical
// transforms (flipping winding and handedness on negative-determinant reflections),
// creates one MeshSubmesh per triangle primitive, and finalizes missing normals,
// tangents, and local AABBs.
class CGltfMeshImporter final : public IMeshImporter
{
public:
  CGltfMeshImporter() noexcept = default;
  ~CGltfMeshImporter() noexcept override = default;

  [[nodiscard]] bool ImportFile(std::string_view _sFilePath, MeshAsset& _rOutMesh) override;
};

} // namespace assets
