#pragma once

#include "assets/MeshImporter.h"

#include <string_view>

namespace assets
{

// glTF 2.0 (.gltf and .glb) geometry importer backed privately by fastgltf.
// Traverses scene node hierarchies in Right-Handed Y-Up space, applies hierarchical
// transforms for rigid meshes (flipping winding and handedness on negative-determinant
// reflections), extracts JOINTS_0 / WEIGHTS_0 into MeshAsset::m_vctSkinData for skinned
// primitives (preserving bind-pose mesh coordinates per glTF 2.0 skinning rules), creates
// one MeshSubmesh per triangle primitive, and finalizes missing normals, tangents, skin
// weights, and local AABBs.
class CGltfMeshImporter final : public IMeshImporter
{
public:
  CGltfMeshImporter() noexcept = default;
  ~CGltfMeshImporter() noexcept override = default;

  [[nodiscard]] bool ImportFile(std::string_view _sFilePath, MeshAsset& _rOutMesh) override;
};

} // namespace assets
