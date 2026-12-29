#pragma once

#include "assets/MeshImporter.h"

#include <string_view>

namespace assets
{

// Autodesk FBX (.fbx) geometry importer backed privately by ufbx.
// Normalizes scenes to Right-Handed Y-Up space in meters, applies node
// geometry-to-world transforms (flipping winding and tangent handedness on
// negative-determinant reflections), extracts top-4 skin deformer influences
// (ufbx_skin_deformer -> JOINTS_0 / WEIGHTS_0 matching CFbxAnimationImporter cluster
// ordering) into MeshAsset::m_vctSkinData when present, triangulates arbitrary polygons,
// splits submeshes by material part, deduplicates vertices, and finalizes missing
// normals, tangents, skin weights, and local AABBs.
class CFbxMeshImporter final : public IMeshImporter
{
public:
  CFbxMeshImporter() noexcept = default;
  ~CFbxMeshImporter() noexcept override = default;

  [[nodiscard]] bool ImportFile(std::string_view _sFilePath, MeshAsset& _rOutMesh) override;
};

} // namespace assets
