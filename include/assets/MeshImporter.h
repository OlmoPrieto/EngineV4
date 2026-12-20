#pragma once

#include "assets/AssetLoader.h"
#include "assets/MeshAsset.h"

#include <string_view>

namespace assets
{

// Clean engine-side abstraction over third-party geometry importers
// (fastgltf, ufbx, tinyobjloader). Third-party types must never leak
// into public headers outside src/assets/.
class IMeshImporter : public IAssetLoader<MeshAsset>
{
public:
  ~IMeshImporter() noexcept override = default;

  // Imports a mesh file directly from disk into a normalized Right-Handed Y-Up MeshAsset.
  [[nodiscard]] virtual bool ImportFile(std::string_view _sFilePath, MeshAsset& _rOutMesh) = 0;

  [[nodiscard]] bool Load(const AssetLoadContext& _rContext, MeshAsset& _rOutAsset) override
  {
    const std::string_view sPath =
        !_rContext.m_sResolvedPath.empty() ? _rContext.m_sResolvedPath : _rContext.m_sVirtualPath;
    if (sPath.empty())
    {
      return false;
    }

    _rOutAsset.Clear();
    if (!ImportFile(sPath, _rOutAsset))
    {
      _rOutAsset.Clear();
      return false;
    }

    return true;
  }

  void Unload(MeshAsset& _rAsset) noexcept override
  {
    _rAsset.Clear();
  }

protected:
  IMeshImporter() noexcept = default;
  IMeshImporter(IMeshImporter&&) noexcept = default;
  IMeshImporter& operator=(IMeshImporter&&) noexcept = default;
};

} // namespace assets
