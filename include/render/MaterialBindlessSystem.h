#pragma once

#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "assets/TextureAsset.h"
#include "render/RenderDevice.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace render
{
  // Bitflags packed into SGpuMaterialData::m_uFlags.
  inline constexpr std::uint32_t kGpuMaterialAlphaModeMask = 0x3u;
  inline constexpr std::uint32_t kGpuMaterialDoubleSidedBit = 1u << 2u;
  inline constexpr std::uint32_t kPbrMaterialTextureSlotCount = 5u;

  // Resolved RHI textures for a MaterialAsset (0:Albedo, 1:Metallic, 2:Roughness, 3:Normal, 4:Emissive).
  // Used by non-bindless fallback paths when IRenderDevice::SupportsBindless() is false.
  struct SMaterialTextureSet
  {
    Texture m_aTextures[kPbrMaterialTextureSlotCount]{};
  };

  // GPU-ready PBR material payload (std430 / Metal buffer aligned to 16 bytes, 80 bytes total).
  // Shared by F1-05b material validation shaders and upcoming F2-01 PBR Metallic-Roughness pass.
  struct alignas(16) SGpuMaterialData
  {
    float m_afAlbedoFactor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float m_afEmissiveFactor[3] = {0.0f, 0.0f, 0.0f};
    float m_fMetallicFactor = 0.0f;

    float m_fRoughnessFactor = 1.0f;
    float m_fNormalScale = 1.0f;
    float m_fAlphaCutoff = 0.5f;
    std::uint32_t m_uFlags = 0u;

    std::uint32_t m_uAlbedoTexIndex = kInvalidBindlessIndex;
    std::uint32_t m_uMetallicTexIndex = kInvalidBindlessIndex;
    std::uint32_t m_uRoughnessTexIndex = kInvalidBindlessIndex;
    std::uint32_t m_uNormalTexIndex = kInvalidBindlessIndex;

    std::uint32_t m_uEmissiveTexIndex = kInvalidBindlessIndex;
    std::uint32_t m_auPad[3] = {0u, 0u, 0u};
  };

  static_assert(sizeof(SGpuMaterialData) == 80u, "SGpuMaterialData must be 80 bytes (std430 16-byte aligned).");
  static_assert(alignof(SGpuMaterialData) == 16u, "SGpuMaterialData alignment must be 16 bytes.");

  // Manages GPU texture upload (with CPU mipmap chains), Bindless table registration,
  // 1x1 fallback textures, and MaterialAsset slot resolution.
  class CMaterialBindlessSystem
  {
  public:
    CMaterialBindlessSystem() = default;
    ~CMaterialBindlessSystem() = default;

    CMaterialBindlessSystem(const CMaterialBindlessSystem &) = delete;
    CMaterialBindlessSystem &operator=(const CMaterialBindlessSystem &) = delete;

    // Creates 1x1 fallback textures (white + flat normal) and registers them in the Bindless table.
    bool Initialize(IRenderDevice &oDevice);

    // Destroys all uploaded textures and fallback textures on the device.
    void Shutdown(IRenderDevice &oDevice);

    [[nodiscard]] bool IsInitialized() const noexcept
    {
      return m_bInitialized;
    }

    // Uploads a CPU TextureAsset (with all mip levels) to the RHI and assigns its Bindless index.
    // If uCacheKey != kInvalidAssetID, reuses an existing GPU upload for the same key + color space.
    Texture UploadTexture(IRenderDevice &oDevice,
                          assets::TextureAsset &rTextureAsset,
                          assets::AssetID uCacheKey = assets::kInvalidAssetID);

    // Loads (via CTextureLoader + mipmaps), uploads, and binds all texture slots of rMaterial
    // to the global Bindless table (or populates pOutTextures for non-bindless fallback),
    // falling back to 1x1 default textures for omitted slots.
    bool ResolveMaterial(IRenderDevice &oDevice,
                         const assets::CAssetManager &rAssetManager,
                         assets::MaterialAsset &rMaterial,
                         SGpuMaterialData &rOutGpuData,
                         std::string *pOutError = nullptr,
                         SMaterialTextureSet *pOutTextures = nullptr);

    // Packs a MaterialAsset into SGpuMaterialData using fallback Bindless indices for unset slots.
    [[nodiscard]] SGpuMaterialData BuildGpuMaterialData(const assets::MaterialAsset &rMaterial) const noexcept;

    [[nodiscard]] Texture GetDefaultWhiteTexture() const noexcept
    {
      return m_oDefaultWhite;
    }

    [[nodiscard]] Texture GetDefaultNormalTexture() const noexcept
    {
      return m_oDefaultNormal;
    }

    [[nodiscard]] std::uint32_t GetUploadedTextureCount() const noexcept
    {
      return static_cast<std::uint32_t>(m_vctOwnedTextures.size());
    }

  private:
    struct SCacheKey
    {
      assets::AssetID m_uAssetId = assets::kInvalidAssetID;
      assets::ETextureColorSpace m_eColorSpace = assets::ETextureColorSpace::Srgb;

      bool operator==(const SCacheKey &oOther) const noexcept
      {
        return m_uAssetId == oOther.m_uAssetId && m_eColorSpace == oOther.m_eColorSpace;
      }
    };

    struct SCacheKeyHash
    {
      std::size_t operator()(const SCacheKey &oKey) const noexcept
      {
        const std::size_t uH1 = std::hash<std::uint64_t>{}(oKey.m_uAssetId);
        const std::size_t uH2 = static_cast<std::size_t>(oKey.m_eColorSpace);
        return uH1 ^ (uH2 + 0x9e3779b9u + (uH1 << 6u) + (uH1 >> 2u));
      }
    };

    bool ResolveTextureSlot(IRenderDevice &oDevice,
                            const assets::CAssetManager &rAssetManager,
                            assets::MaterialTextureSlot &rSlot,
                            assets::ETextureColorSpace eColorSpace,
                            Texture oFallbackTexture,
                            Texture *pOutTexture,
                            std::string *pOutError);

    Texture m_oDefaultWhite{};
    Texture m_oDefaultNormal{};
    std::unordered_map<SCacheKey, Texture, SCacheKeyHash> m_dctTextureCache;
    std::vector<Texture> m_vctOwnedTextures;
    bool m_bInitialized = false;
  };
} // namespace render
