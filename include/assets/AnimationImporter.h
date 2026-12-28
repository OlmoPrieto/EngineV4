#pragma once

#include "assets/AnimationClip.h"
#include "assets/SkeletonAsset.h"

#include <string_view>
#include <utility>
#include <vector>

namespace assets
{

// Aggregated result produced by skeletal/animation importers (.gltf/.glb, .fbx),
// containing the extracted skeleton (if present) and all animation clips bound to it.
struct SkeletalImportResult
{
  SkeletonAsset m_oSkeleton;
  std::vector<AnimationClip> m_vctClips;

  [[nodiscard]] bool HasSkeleton() const noexcept
  {
    return !m_oSkeleton.IsEmpty();
  }

  [[nodiscard]] bool HasClips() const noexcept
  {
    return !m_vctClips.empty();
  }

  void Clear() noexcept
  {
    m_oSkeleton.Clear();
    m_vctClips.clear();
  }
};

// Clean engine-side abstraction over third-party skeletal/animation importers
// (fastgltf in F5-01a, ufbx in F5-01b). Third-party types must never leak into
// public headers outside src/assets/.
class ISkeletalImporter
{
public:
  virtual ~ISkeletalImporter() noexcept = default;

  ISkeletalImporter(const ISkeletalImporter&) = delete;
  ISkeletalImporter& operator=(const ISkeletalImporter&) = delete;

  // Imports the primary skeleton (if present) and all animation clips from _sFilePath
  // normalized to Right-Handed Y-Up space (meters / seconds).
  [[nodiscard]] virtual bool ImportFile(
      std::string_view _sFilePath,
      SkeletalImportResult& _rOutResult) = 0;

  // Convenience helper importing only the primary skeleton from _sFilePath.
  [[nodiscard]] virtual bool ImportSkeleton(
      std::string_view _sFilePath,
      SkeletonAsset& _rOutSkeleton)
  {
    _rOutSkeleton.Clear();
    SkeletalImportResult oResult;
    if (!ImportFile(_sFilePath, oResult) || !oResult.HasSkeleton())
    {
      return false;
    }

    _rOutSkeleton = std::move(oResult.m_oSkeleton);
    return true;
  }

  // Convenience helper importing all animation clips from _sFilePath.
  // If _pSkeleton is non-null, rebinds all imported clips to _pSkeleton by joint name.
  [[nodiscard]] virtual bool ImportClips(
      std::string_view _sFilePath,
      std::vector<AnimationClip>& _rOutClips,
      const SkeletonAsset* _pSkeleton = nullptr)
  {
    _rOutClips.clear();
    SkeletalImportResult oResult;
    if (!ImportFile(_sFilePath, oResult) || !oResult.HasClips())
    {
      return false;
    }

    if (_pSkeleton != nullptr)
    {
      for (AnimationClip& rClip : oResult.m_vctClips)
      {
        (void)rClip.BindToSkeleton(*_pSkeleton);
      }
    }

    _rOutClips = std::move(oResult.m_vctClips);
    return true;
  }

protected:
  ISkeletalImporter() noexcept = default;
  ISkeletalImporter(ISkeletalImporter&&) noexcept = default;
  ISkeletalImporter& operator=(ISkeletalImporter&&) noexcept = default;
};

} // namespace assets
