#pragma once

#include "core/containers/Handle.h"
#include "scene/SceneHandles.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace assets
{

// 64-bit deterministic hash of a normalized virtual asset path.
using AssetID = scene::AssetId;
using AssetId = AssetID;
inline constexpr AssetID kInvalidAssetID = scene::kInvalidAssetId;
inline constexpr AssetId kInvalidAssetId = kInvalidAssetID;

// Deterministic RTTI-free asset type identifier (assigned monotonically starting at 1).
using AssetTypeId = uint32_t;
inline constexpr AssetTypeId kInvalidAssetTypeId = 0u;

// Standard pipeline asset extensions reserved across Fase 1, Fase 5, and Fase 7.
inline constexpr std::string_view kExtGltf = ".gltf";
inline constexpr std::string_view kExtGlb = ".glb";
inline constexpr std::string_view kExtFbx = ".fbx";
inline constexpr std::string_view kExtObj = ".obj";
inline constexpr std::string_view kExtMat = ".mat";
inline constexpr std::string_view kExtPsy = ".psy";
inline constexpr std::string_view kExtPrefab = ".prefab";
inline constexpr std::string_view kExtFont = ".font";
inline constexpr std::string_view kExtScene = ".scene";

// Standard audio asset extensions supported by audio::CAudioClipLoader (F7-02).
inline constexpr std::string_view kExtWav = ".wav";
inline constexpr std::string_view kExtOgg = ".ogg";
inline constexpr std::string_view kExtMp3 = ".mp3";
inline constexpr std::string_view kExtFlac = ".flac";

inline constexpr std::array<std::string_view, 4> kStandardAudioExtensions = {
    kExtWav,
    kExtOgg,
    kExtMp3,
    kExtFlac
};

inline constexpr std::array<std::string_view, 6> kStandardAssetExtensions = {
    kExtGltf,
    kExtGlb,
    kExtFbx,
    kExtObj,
    kExtMat,
    kExtPsy
};

// Standard image and GPU-compressed texture extensions supported by CTextureLoader.
inline constexpr std::string_view kExtPng = ".png";
inline constexpr std::string_view kExtJpg = ".jpg";
inline constexpr std::string_view kExtJpeg = ".jpeg";
inline constexpr std::string_view kExtTga = ".tga";
inline constexpr std::string_view kExtBmp = ".bmp";
inline constexpr std::string_view kExtKtx2 = ".ktx2";
inline constexpr std::string_view kExtDds = ".dds";

inline constexpr std::array<std::string_view, 2> kCompressedTextureExtensions = {
    kExtKtx2,
    kExtDds
};

inline constexpr std::array<std::string_view, 7> kStandardTextureExtensions = {
    kExtPng,
    kExtJpg,
    kExtJpeg,
    kExtTga,
    kExtBmp,
    kExtKtx2,
    kExtDds
};

// Explicit load result code (exception-free core).
enum class EAssetLoadStatus : uint8_t
{
  Success = 0u,
  InvalidPath,
  LoaderNotFound,
  TypeMismatch,
  LoadFailed,
  PoolFull
};

// Residency/loading lifecycle state of an asset handle in CAssetManager.
enum class EAssetState : uint8_t
{
  Unloaded = 0u,
  Loading,
  Loaded,
  Failed
};

// Maps an asset C++ type to its generational Handle tag type.
// Specialize this trait (or use ASSETS_BIND_HANDLE_TAG) for engine asset types
// (e.g. MeshAsset -> scene::MeshTag) so AssetHandle<MeshAsset> is identical to scene::MeshHandle.
template <typename TAsset>
struct AssetHandleTraits
{
  using TagType = TAsset;
};

// Inverse mapping from a generational Handle tag type back to its asset C++ type,
// enabling automatic template argument deduction in CAssetManager::Get/IsLoaded/Unload(hHandle).
template <typename TTag>
struct AssetTagTraits
{
  using AssetType = TTag;
};

#define ASSETS_BIND_HANDLE_TAG(TAssetType, THandleTag) \
  namespace assets                                     \
  {                                                    \
  template <>                                          \
  struct AssetHandleTraits<TAssetType>                 \
  {                                                    \
    using TagType = THandleTag;                        \
  };                                                   \
  template <>                                          \
  struct AssetTagTraits<THandleTag>                    \
  {                                                    \
    using AssetType = TAssetType;                      \
  };                                                   \
  }

template <typename TAsset>
using AssetHandle = core::containers::Handle<typename AssetHandleTraits<TAsset>::TagType>;

namespace detail
{

[[nodiscard]] AssetTypeId AllocateAssetTypeId() noexcept;

} // namespace detail

// RTTI-free compile-time/runtime type id generator for asset types.
template <typename TAsset>
struct AssetType
{
  [[nodiscard]] static AssetTypeId Id() noexcept
  {
    static const AssetTypeId s_uId = detail::AllocateAssetTypeId();
    return s_uId;
  }
};

// Normalizes a virtual asset path for cross-platform determinism:
// - Converts '\\' to '/'
// - Collapses repeated '/'
// - Strips leading "./" and '/'
// - Lowercases ASCII characters
[[nodiscard]] std::string NormalizeAssetPath(std::string_view _sVirtualPath);

// Normalizes a file extension to lowercase with a single leading '.' (e.g. "GLB" -> ".glb").
// Returns an empty string if the input has no valid extension characters.
[[nodiscard]] std::string NormalizeAssetExtension(std::string_view _sExtension);

// Extracts the normalized lowercase extension (including '.') from a virtual path.
// Ignores dots inside directory segments and leading dots in filenames.
[[nodiscard]] std::string ExtractAssetExtension(std::string_view _sVirtualPath);

// Computes a deterministic 64-bit FNV-1a hash from an already-normalized virtual path.
// Returns kInvalidAssetID (0) if _sNormalizedPath is empty; remaps a 0 hash to 1.
[[nodiscard]] AssetID HashNormalizedAssetPath(std::string_view _sNormalizedPath) noexcept;

// Normalizes _sVirtualPath and computes its deterministic 64-bit AssetID.
[[nodiscard]] AssetID HashAssetPath(std::string_view _sVirtualPath);

} // namespace assets
