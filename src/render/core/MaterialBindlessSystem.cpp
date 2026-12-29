#include "render/MaterialBindlessSystem.h"

#include "assets/TextureLoader.h"

namespace render
{
  namespace
  {
    void SetError(std::string *pOutError, const std::string &sMessage)
    {
      if (pOutError)
        *pOutError = sMessage;
    }

    ETextureFormat ResolveRenderTextureFormat(assets::ETexturePixelFormat ePixelFormat,
                                              assets::ETextureColorSpace eColorSpace) noexcept
    {
      const bool bSrgb = (eColorSpace == assets::ETextureColorSpace::Srgb);
      switch (ePixelFormat)
      {
      case assets::ETexturePixelFormat::RGBA8:
        return bSrgb ? ETextureFormat::RGBA8Srgb : ETextureFormat::RGBA8Unorm;
      case assets::ETexturePixelFormat::BC7:
        return bSrgb ? ETextureFormat::BC7Srgb : ETextureFormat::BC7Unorm;
      case assets::ETexturePixelFormat::ASTC_4x4:
        return bSrgb ? ETextureFormat::ASTC_4x4_Srgb : ETextureFormat::ASTC_4x4_Unorm;
      case assets::ETexturePixelFormat::ASTC_6x6:
        return bSrgb ? ETextureFormat::ASTC_6x6_Srgb : ETextureFormat::ASTC_6x6_Unorm;
      case assets::ETexturePixelFormat::ASTC_8x8:
        return bSrgb ? ETextureFormat::ASTC_8x8_Srgb : ETextureFormat::ASTC_8x8_Unorm;
      }
      return bSrgb ? ETextureFormat::RGBA8Srgb : ETextureFormat::RGBA8Unorm;
    }

    Texture UploadTextureAssetInternal(IRenderDevice &oDevice, const assets::TextureAsset &rAsset)
    {
      if (!rAsset.IsValid())
        return {};

      std::vector<TextureMipData> vctMips;
      vctMips.reserve(rAsset.m_vctMipLevels.size());
      for (const assets::TextureMipLevel &rLevel : rAsset.m_vctMipLevels)
      {
        TextureMipData oMip{};
        oMip.width = static_cast<int>(rLevel.m_uWidth);
        oMip.height = static_cast<int>(rLevel.m_uHeight);
        oMip.pRgba = rLevel.m_vctRgba.data();
        oMip.uByteSize = rLevel.m_vctRgba.size();
        vctMips.push_back(oMip);
      }

      TextureUploadDesc oDesc{};
      oDesc.width = static_cast<int>(rAsset.m_uWidth);
      oDesc.height = static_cast<int>(rAsset.m_uHeight);
      oDesc.srgb = (rAsset.m_eColorSpace == assets::ETextureColorSpace::Srgb);
      oDesc.format = ResolveRenderTextureFormat(rAsset.m_ePixelFormat, rAsset.m_eColorSpace);
      oDesc.mipCount = static_cast<std::uint32_t>(vctMips.size());
      oDesc.pMips = vctMips.data();

      return oDevice.CreateTextureWithMips(oDesc);
    }
  } // namespace

  bool CMaterialBindlessSystem::Initialize(IRenderDevice &oDevice)
  {
    Shutdown(oDevice);

    const assets::TextureAsset oWhiteCpu =
        assets::TextureAsset::CreateSolidRGBA(255u, 255u, 255u, 255u, assets::ETextureColorSpace::Linear);
    const assets::TextureAsset oNormalCpu =
        assets::TextureAsset::CreateSolidRGBA(128u, 128u, 255u, 255u, assets::ETextureColorSpace::Linear);

    m_oDefaultWhite = UploadTextureAssetInternal(oDevice, oWhiteCpu);
    m_oDefaultNormal = UploadTextureAssetInternal(oDevice, oNormalCpu);

    if (!m_oDefaultWhite || !m_oDefaultNormal)
    {
      Shutdown(oDevice);
      return false;
    }

    m_bInitialized = true;
    return true;
  }

  void CMaterialBindlessSystem::Shutdown(IRenderDevice &oDevice)
  {
    for (const Texture &oTex : m_vctOwnedTextures)
    {
      if (oTex)
        oDevice.DestroyTexture(oTex);
    }
    m_vctOwnedTextures.clear();
    m_dctTextureCache.clear();

    if (m_oDefaultNormal)
      oDevice.DestroyTexture(m_oDefaultNormal);
    if (m_oDefaultWhite)
      oDevice.DestroyTexture(m_oDefaultWhite);
    m_oDefaultNormal = {};
    m_oDefaultWhite = {};
    m_bInitialized = false;
  }

  Texture CMaterialBindlessSystem::UploadTexture(IRenderDevice &oDevice,
                                                 assets::TextureAsset &rTextureAsset,
                                                 assets::AssetID uCacheKey)
  {
    if (!m_bInitialized || !rTextureAsset.IsValid())
      return {};

    if (uCacheKey != assets::kInvalidAssetID)
    {
      const SCacheKey oKey{uCacheKey, rTextureAsset.m_eColorSpace};
      const auto it = m_dctTextureCache.find(oKey);
      if (it != m_dctTextureCache.end())
      {
        rTextureAsset.m_uBindlessIndex = it->second.bindlessIndex;
        return it->second;
      }
    }

    const Texture oGpuTex = UploadTextureAssetInternal(oDevice, rTextureAsset);
    if (!oGpuTex)
      return {};

    rTextureAsset.m_uBindlessIndex = oGpuTex.bindlessIndex;
    m_vctOwnedTextures.push_back(oGpuTex);

    if (uCacheKey != assets::kInvalidAssetID)
      m_dctTextureCache.emplace(SCacheKey{uCacheKey, rTextureAsset.m_eColorSpace}, oGpuTex);

    return oGpuTex;
  }

  bool CMaterialBindlessSystem::ResolveTextureSlot(IRenderDevice &oDevice,
                                                   const assets::CAssetManager &rAssetManager,
                                                   assets::MaterialTextureSlot &rSlot,
                                                   assets::ETextureColorSpace eColorSpace,
                                                   Texture oFallbackTexture,
                                                   Texture *pOutTexture,
                                                   std::string *pOutError)
  {
    const std::uint32_t uFallbackBindlessIndex = oFallbackTexture.bindlessIndex;
    if (!rSlot.HasTexturePath())
    {
      rSlot.m_uBindlessIndex = uFallbackBindlessIndex;
      if (pOutTexture)
        *pOutTexture = oFallbackTexture;
      return true;
    }

    const SCacheKey oKey{rSlot.m_uAssetId, eColorSpace};
    const auto it = m_dctTextureCache.find(oKey);
    if (it != m_dctTextureCache.end())
    {
      rSlot.m_uBindlessIndex = it->second.bindlessIndex;
      if (pOutTexture)
        *pOutTexture = it->second;
      return true;
    }

    const std::string sResolvedPath = rAssetManager.ResolvePath(rSlot.m_sPath);
    assets::TextureAsset oCpuTexture;
    std::string sLoadError;
    if (!assets::CTextureLoader::LoadFromFile(sResolvedPath, oCpuTexture, eColorSpace, true, &sLoadError))
    {
      rSlot.m_uBindlessIndex = uFallbackBindlessIndex;
      if (pOutTexture)
        *pOutTexture = oFallbackTexture;
      SetError(pOutError, "Failed to load texture '" + rSlot.m_sPath + "': " + sLoadError);
      return false;
    }

    const Texture oGpuTex = UploadTexture(oDevice, oCpuTexture, rSlot.m_uAssetId);
    if (!oGpuTex || (oDevice.SupportsBindless() && oGpuTex.bindlessIndex == kInvalidBindlessIndex))
    {
      rSlot.m_uBindlessIndex = uFallbackBindlessIndex;
      if (pOutTexture)
        *pOutTexture = oFallbackTexture;
      SetError(pOutError, "Failed to upload texture '" + rSlot.m_sPath + "'.");
      return false;
    }

    rSlot.m_uBindlessIndex = oGpuTex.bindlessIndex;
    if (pOutTexture)
      *pOutTexture = oGpuTex;
    return true;
  }

  bool CMaterialBindlessSystem::ResolveMaterial(IRenderDevice &oDevice,
                                                const assets::CAssetManager &rAssetManager,
                                                assets::MaterialAsset &rMaterial,
                                                SGpuMaterialData &rOutGpuData,
                                                std::string *pOutError,
                                                SMaterialTextureSet *pOutTextures)
  {
    if (pOutError)
      pOutError->clear();

    if (!m_bInitialized || !rMaterial.IsValid())
    {
      SetError(pOutError, "CMaterialBindlessSystem is not initialized or MaterialAsset is invalid.");
      return false;
    }

    Texture *pAlbedo = pOutTextures ? &pOutTextures->m_aTextures[0] : nullptr;
    Texture *pMetallic = pOutTextures ? &pOutTextures->m_aTextures[1] : nullptr;
    Texture *pRoughness = pOutTextures ? &pOutTextures->m_aTextures[2] : nullptr;
    Texture *pNormal = pOutTextures ? &pOutTextures->m_aTextures[3] : nullptr;
    Texture *pEmissive = pOutTextures ? &pOutTextures->m_aTextures[4] : nullptr;

    if (!ResolveTextureSlot(oDevice, rAssetManager, rMaterial.m_oAlbedoMap, assets::ETextureColorSpace::Srgb,
                            m_oDefaultWhite, pAlbedo, pOutError))
      return false;
    if (!ResolveTextureSlot(oDevice, rAssetManager, rMaterial.m_oMetallicMap, assets::ETextureColorSpace::Linear,
                            m_oDefaultWhite, pMetallic, pOutError))
      return false;
    if (!ResolveTextureSlot(oDevice, rAssetManager, rMaterial.m_oRoughnessMap, assets::ETextureColorSpace::Linear,
                            m_oDefaultWhite, pRoughness, pOutError))
      return false;
    if (!ResolveTextureSlot(oDevice, rAssetManager, rMaterial.m_oNormalMap, assets::ETextureColorSpace::Linear,
                            m_oDefaultNormal, pNormal, pOutError))
      return false;
    if (!ResolveTextureSlot(oDevice, rAssetManager, rMaterial.m_oEmissiveMap, assets::ETextureColorSpace::Srgb,
                            m_oDefaultWhite, pEmissive, pOutError))
      return false;

    rOutGpuData = BuildGpuMaterialData(rMaterial);
    return true;
  }

  SGpuMaterialData CMaterialBindlessSystem::BuildGpuMaterialData(
      const assets::MaterialAsset &rMaterial) const noexcept
  {
    SGpuMaterialData oGpu{};
    oGpu.m_afAlbedoFactor[0] = rMaterial.m_v4AlbedoFactor.m_fX;
    oGpu.m_afAlbedoFactor[1] = rMaterial.m_v4AlbedoFactor.m_fY;
    oGpu.m_afAlbedoFactor[2] = rMaterial.m_v4AlbedoFactor.m_fZ;
    oGpu.m_afAlbedoFactor[3] = rMaterial.m_v4AlbedoFactor.m_fW;

    oGpu.m_afEmissiveFactor[0] = rMaterial.m_v3EmissiveFactor.m_fX;
    oGpu.m_afEmissiveFactor[1] = rMaterial.m_v3EmissiveFactor.m_fY;
    oGpu.m_afEmissiveFactor[2] = rMaterial.m_v3EmissiveFactor.m_fZ;
    oGpu.m_fMetallicFactor = rMaterial.m_fMetallicFactor;

    oGpu.m_fRoughnessFactor = rMaterial.m_fRoughnessFactor;
    oGpu.m_fNormalScale = rMaterial.m_fNormalScale;
    oGpu.m_fAlphaCutoff = rMaterial.m_fAlphaCutoff;

    std::uint32_t uFlags = static_cast<std::uint32_t>(rMaterial.m_eAlphaMode) & kGpuMaterialAlphaModeMask;
    if (rMaterial.m_bDoubleSided)
      uFlags |= kGpuMaterialDoubleSidedBit;
    oGpu.m_uFlags = uFlags;

    const std::uint32_t uWhiteIdx = m_oDefaultWhite.bindlessIndex;
    const std::uint32_t uNormalIdx = m_oDefaultNormal.bindlessIndex;

    oGpu.m_uAlbedoTexIndex =
        rMaterial.m_oAlbedoMap.HasBindlessIndex() ? rMaterial.m_oAlbedoMap.m_uBindlessIndex : uWhiteIdx;
    oGpu.m_uMetallicTexIndex =
        rMaterial.m_oMetallicMap.HasBindlessIndex() ? rMaterial.m_oMetallicMap.m_uBindlessIndex : uWhiteIdx;
    oGpu.m_uRoughnessTexIndex =
        rMaterial.m_oRoughnessMap.HasBindlessIndex() ? rMaterial.m_oRoughnessMap.m_uBindlessIndex : uWhiteIdx;
    oGpu.m_uNormalTexIndex =
        rMaterial.m_oNormalMap.HasBindlessIndex() ? rMaterial.m_oNormalMap.m_uBindlessIndex : uNormalIdx;
    oGpu.m_uEmissiveTexIndex =
        rMaterial.m_oEmissiveMap.HasBindlessIndex() ? rMaterial.m_oEmissiveMap.m_uBindlessIndex : uWhiteIdx;

    return oGpu;
  }
} // namespace render
