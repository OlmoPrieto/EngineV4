#pragma once

#include "assets/MeshImporter.h"

#include <string_view>

namespace assets
{

// Wavefront .obj geometry importer backed privately by tinyobjloader_c.
// Normalizes triangulated geometry (including CCW fan triangulation for quads/polygons),
// deduplicates vertices, splits submeshes by material slot, and finalizes missing
// normals, tangents, and local AABBs in Right-Handed Y-Up space.
class CObjMeshImporter final : public IMeshImporter
{
public:
  CObjMeshImporter() noexcept = default;
  ~CObjMeshImporter() noexcept override = default;

  [[nodiscard]] bool ImportFile(std::string_view _sFilePath, MeshAsset& _rOutMesh) override;
};

} // namespace assets
