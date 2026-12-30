#include "render/ShadowPass.h"

#include "assets/MeshAsset.h"
#include "core/math/Vec4.h"
#include "render/SkinningSystem.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>

namespace render
{
  namespace
  {
    void SetError(std::string *pOutError, const std::string &sMessage)
    {
      if (pOutError)
        *pOutError = sMessage;
    }

    [[nodiscard]] core::math::Vec3 SafeNormalizeLightDir(const core::math::Vec3 &v3DirectionToLight) noexcept
    {
      const float fLenSq = v3DirectionToLight.LengthSquared();
      if (!std::isfinite(fLenSq) || fLenSq <= 1e-8f)
        return core::math::Vec3(0.0f, 1.0f, 0.0f);
      return v3DirectionToLight / std::sqrt(fLenSq);
    }

    [[nodiscard]] core::math::Vec3 SelectNonCollinearUp(const core::math::Vec3 &v3DirToLight) noexcept
    {
      return (std::fabs(v3DirToLight.m_fY) > 0.99f) ? core::math::Vec3(0.0f, 0.0f, 1.0f)
                                                    : core::math::Vec3(0.0f, 1.0f, 0.0f);
    }

    [[nodiscard]] constexpr std::uint32_t AlignUpU32(std::uint32_t uValue, std::uint32_t uAlignment) noexcept
    {
      return (uValue + (uAlignment - 1u)) & ~(uAlignment - 1u);
    }

    [[nodiscard]] PipelineDesc3D MakeShadowPipelineDesc(Shader oShader,
                                                        bool bDoubleSided,
                                                        const SShadowPassConfig &rConfig) noexcept
    {
      PipelineDesc3D oDesc{};
      oDesc.shader = oShader;
      oDesc.vertexStride = static_cast<std::uint32_t>(sizeof(assets::MeshVertex));
      oDesc.attributeCount = 1u;
      oDesc.attributes[0] = {0u, VertexFormat::Float3,
                             static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v3Position))};
      oDesc.depth = {DepthFormat::D32Float, true, true, CompareOp::GreaterOrEqual};
      oDesc.raster = {bDoubleSided ? CullMode::None : CullMode::Back,
                      false,
                      BlendMode::Opaque,
                      rConfig.m_fRasterDepthBiasConstant,
                      rConfig.m_fRasterDepthBiasSlope,
                      0.0f};
      oDesc.hasColorAttachment = false;
      return oDesc;
    }

    [[nodiscard]] PipelineDesc3D MakeShadowSkinnedPipelineDesc(Shader oShader,
                                                               bool bDoubleSided,
                                                               const SShadowPassConfig &rConfig) noexcept
    {
      PipelineDesc3D oDesc{};
      oDesc.shader = oShader;
      oDesc.vertexStride = static_cast<std::uint32_t>(sizeof(assets::SkinnedMeshVertex));
      oDesc.attributeCount = 3u;
      oDesc.attributes[0] = {0u, VertexFormat::Float3,
                             static_cast<std::uint32_t>(offsetof(assets::SkinnedMeshVertex, m_v3Position))};
      oDesc.attributes[1] = {4u, VertexFormat::UShort4,
                             static_cast<std::uint32_t>(offsetof(assets::SkinnedMeshVertex, m_auJoints))};
      oDesc.attributes[2] = {5u, VertexFormat::Float4,
                             static_cast<std::uint32_t>(offsetof(assets::SkinnedMeshVertex, m_v4Weights))};
      oDesc.depth = {DepthFormat::D32Float, true, true, CompareOp::GreaterOrEqual};
      oDesc.raster = {bDoubleSided ? CullMode::None : CullMode::Back,
                      false,
                      BlendMode::Opaque,
                      rConfig.m_fRasterDepthBiasConstant,
                      rConfig.m_fRasterDepthBiasSlope,
                      0.0f};
      oDesc.hasColorAttachment = false;
      return oDesc;
    }
  } // namespace

  core::math::Mat4 ComputeDirectionalLightViewProj(const core::math::Vec3 &v3DirectionToLight,
                                                   const SDirectionalShadowFrustumDesc &rDesc) noexcept
  {
    const core::math::Vec3 v3DirToLight = SafeNormalizeLightDir(v3DirectionToLight);
    const core::math::Vec3 v3Up = SelectNonCollinearUp(v3DirToLight);

    const float fHalfX = std::isfinite(rDesc.m_fHalfExtentX) ? std::max(rDesc.m_fHalfExtentX, 1e-3f) : 12.0f;
    const float fHalfY = std::isfinite(rDesc.m_fHalfExtentY) ? std::max(rDesc.m_fHalfExtentY, 1e-3f) : 12.0f;
    const float fNear = std::isfinite(rDesc.m_fNearPlane) ? std::max(rDesc.m_fNearPlane, 1e-3f) : 0.5f;
    const float fBack = std::isfinite(rDesc.m_fBackDistance) ? std::max(rDesc.m_fBackDistance, fNear + 1e-3f)
                                                             : (fNear + 25.0f);
    const float fForward = std::isfinite(rDesc.m_fForwardDistance) ? std::max(rDesc.m_fForwardDistance, 1e-3f) : 25.0f;
    const float fFar = fBack + fForward;

    const core::math::Vec3 v3Focus(std::isfinite(rDesc.m_v3FocusCenter.m_fX) ? rDesc.m_v3FocusCenter.m_fX : 0.0f,
                                   std::isfinite(rDesc.m_v3FocusCenter.m_fY) ? rDesc.m_v3FocusCenter.m_fY : 0.0f,
                                   std::isfinite(rDesc.m_v3FocusCenter.m_fZ) ? rDesc.m_v3FocusCenter.m_fZ : 0.0f);
    const core::math::Vec3 v3Eye = v3Focus + v3DirToLight * fBack;

    const core::math::Mat4 m4View = core::math::Mat4::LookAt(v3Eye, v3Focus, v3Up);
    const core::math::Mat4 m4Proj =
        core::math::Mat4::OrthographicReverseZ(-fHalfX, fHalfX, -fHalfY, fHalfY, fNear, fFar);
    core::math::Mat4 m4LightViewProj = m4Proj * m4View;

    if (rDesc.m_bStabilizeTexels && rDesc.m_uShadowMapResolution > 0u)
    {
      const core::math::Vec4 v4OriginClip = m4LightViewProj * core::math::Vec4(0.0f, 0.0f, 0.0f, 1.0f);
      const float fHalfRes = 0.5f * static_cast<float>(rDesc.m_uShadowMapResolution);
      const float fTexelX = v4OriginClip.m_fX * fHalfRes;
      const float fTexelY = v4OriginClip.m_fY * fHalfRes;
      const float fSnapOffsetX = (std::round(fTexelX) - fTexelX) / fHalfRes;
      const float fSnapOffsetY = (std::round(fTexelY) - fTexelY) / fHalfRes;

      // Orthographic row 3 is [0, 0, 0, 1], so adding clip-space X/Y offsets to column 3 snaps texels cleanly.
      m4LightViewProj(3u, 0u) += fSnapOffsetX;
      m4LightViewProj(3u, 1u) += fSnapOffsetY;
    }

    return m4LightViewProj;
  }

  core::math::Mat4 ComputeDirectionalLightViewProjForBounds(const core::math::Vec3 &v3DirectionToLight,
                                                            const core::math::AABB &rWorldBounds,
                                                            float fBackMargin,
                                                            std::uint32_t uShadowMapResolution,
                                                            bool bStabilizeTexels) noexcept
  {
    SDirectionalShadowFrustumDesc oDesc{};
    oDesc.m_uShadowMapResolution = uShadowMapResolution;
    oDesc.m_bStabilizeTexels = bStabilizeTexels;

    if (!rWorldBounds.IsValid())
      return ComputeDirectionalLightViewProj(v3DirectionToLight, oDesc);

    const core::math::Vec3 v3DirToLight = SafeNormalizeLightDir(v3DirectionToLight);
    const core::math::Vec3 v3Up = SelectNonCollinearUp(v3DirToLight);
    const core::math::Vec3 v3Center = rWorldBounds.Center();

    // Right-Handed LookAt looking along -v3DirToLight with eye 1m toward the light from v3Center.
    const core::math::Mat4 m4BaseView = core::math::Mat4::LookAt(v3Center + v3DirToLight, v3Center, v3Up);

    float fMinX = std::numeric_limits<float>::infinity();
    float fMaxX = -std::numeric_limits<float>::infinity();
    float fMinY = std::numeric_limits<float>::infinity();
    float fMaxY = -std::numeric_limits<float>::infinity();
    float fMinZ = std::numeric_limits<float>::infinity();
    float fMaxZ = -std::numeric_limits<float>::infinity();

    for (std::uint32_t uCorner = 0u; uCorner < 8u; ++uCorner)
    {
      const core::math::Vec3 v3Corner((uCorner & 1u) ? rWorldBounds.m_v3Max.m_fX : rWorldBounds.m_v3Min.m_fX,
                                      (uCorner & 2u) ? rWorldBounds.m_v3Max.m_fY : rWorldBounds.m_v3Min.m_fY,
                                      (uCorner & 4u) ? rWorldBounds.m_v3Max.m_fZ : rWorldBounds.m_v3Min.m_fZ);
      const core::math::Vec3 v3LightSpace = m4BaseView.TransformPoint(v3Corner);
      fMinX = std::min(fMinX, v3LightSpace.m_fX);
      fMaxX = std::max(fMaxX, v3LightSpace.m_fX);
      fMinY = std::min(fMinY, v3LightSpace.m_fY);
      fMaxY = std::max(fMaxY, v3LightSpace.m_fY);
      fMinZ = std::min(fMinZ, v3LightSpace.m_fZ);
      fMaxZ = std::max(fMaxZ, v3LightSpace.m_fZ);
    }

    const float fHalfX = std::max(0.5f * (fMaxX - fMinX), 1e-3f);
    const float fHalfY = std::max(0.5f * (fMaxY - fMinY), 1e-3f);
    const float fTexelPadX = (bStabilizeTexels && uShadowMapResolution > 0u)
                                 ? (2.0f * fHalfX / static_cast<float>(uShadowMapResolution))
                                 : 0.0f;
    const float fTexelPadY = (bStabilizeTexels && uShadowMapResolution > 0u)
                                 ? (2.0f * fHalfY / static_cast<float>(uShadowMapResolution))
                                 : 0.0f;

    const float fSafeBackMargin = std::isfinite(fBackMargin) ? std::max(fBackMargin, 0.0f) : 10.0f;
    oDesc.m_v3FocusCenter = v3Center;
    oDesc.m_fHalfExtentX = fHalfX + fTexelPadX;
    oDesc.m_fHalfExtentY = fHalfY + fTexelPadY;
    oDesc.m_fNearPlane = 0.5f;
    // In m4BaseView, v3Center sits at z = -1.0f; fMaxZ is the corner closest to the light source.
    oDesc.m_fBackDistance = std::max(fMaxZ + 1.0f, 0.0f) + fSafeBackMargin + oDesc.m_fNearPlane;
    oDesc.m_fForwardDistance = std::max(-1.0f - fMinZ, 0.0f) + 0.5f;

    return ComputeDirectionalLightViewProj(v3DirToLight, oDesc);
  }

  core::math::Vec3 ProjectWorldToShadowUvDepth(const core::math::Mat4 &rLightViewProj,
                                               const core::math::Vec3 &v3WorldPos) noexcept
  {
    const core::math::Vec4 v4Clip = rLightViewProj * core::math::Vec4(v3WorldPos, 1.0f);
    const float fInvW = (std::fabs(v4Clip.m_fW) > 1e-6f) ? (1.0f / v4Clip.m_fW) : 1.0f;
    const float fNdcX = v4Clip.m_fX * fInvW;
    const float fNdcY = v4Clip.m_fY * fInvW;
    const float fNdcZ = v4Clip.m_fZ * fInvW;
    return core::math::Vec3(fNdcX * 0.5f + 0.5f, 0.5f - fNdcY * 0.5f, fNdcZ);
  }

  float EvaluateDirectionalShadowVisibility(const SGpuDirectionalShadowData &rShadowData,
                                            const float *pShadowDepthMap,
                                            const core::math::Vec3 &v3WorldPos,
                                            const core::math::Vec3 &v3GeomNormal,
                                            const core::math::Vec3 &v3DirToLight) noexcept
  {
    if ((rShadowData.m_uFlags & kGpuDirectionalShadowEnabledBit) == 0u ||
        pShadowDepthMap == nullptr ||
        rShadowData.m_uShadowMapWidth == 0u ||
        rShadowData.m_uShadowMapHeight == 0u)
    {
      return 1.0f;
    }

    const core::math::Vec3 v3N = SafeNormalizeLightDir(v3GeomNormal);
    const core::math::Vec3 v3L = SafeNormalizeLightDir(v3DirToLight);
    const float fNdotLGeom = std::clamp(core::math::Dot(v3N, v3L), 0.0f, 1.0f);

    const core::math::Vec3 v3BiasedWorldPos =
        ApplyShadowNormalOffsetBias(v3WorldPos, v3N, v3L, rShadowData.m_afBiasAndTexelSize[1]);

    core::math::Mat4 m4LightViewProj{};
    std::memcpy(m4LightViewProj.Data(), rShadowData.m_afLightViewProj, sizeof(rShadowData.m_afLightViewProj));

    const core::math::Vec3 v3UvDepth = ProjectWorldToShadowUvDepth(m4LightViewProj, v3BiasedWorldPos);
    if (!IsShadowUvDepthInFrustum(v3UvDepth))
      return 1.0f;

    const float fDepthBias = ComputeShadowReceiverDepthBias(rShadowData.m_afBiasAndTexelSize[0], fNdotLGeom);
    const float fBiasedReceiverDepth = v3UvDepth.m_fZ + fDepthBias;

    const std::uint32_t uWidth = rShadowData.m_uShadowMapWidth;
    const std::uint32_t uHeight = rShadowData.m_uShadowMapHeight;
    auto SampleNearestDepth = [pShadowDepthMap, uWidth, uHeight](float fU, float fV) noexcept -> float {
      const float fClampedU = std::clamp(fU, 0.0f, 1.0f);
      const float fClampedV = std::clamp(fV, 0.0f, 1.0f);
      const std::uint32_t uX = std::min(
          static_cast<std::uint32_t>(std::floor(fClampedU * static_cast<float>(uWidth))), uWidth - 1u);
      const std::uint32_t uY = std::min(
          static_cast<std::uint32_t>(std::floor(fClampedV * static_cast<float>(uHeight))), uHeight - 1u);
      return pShadowDepthMap[static_cast<std::size_t>(uY) * static_cast<std::size_t>(uWidth) +
                             static_cast<std::size_t>(uX)];
    };

    if ((rShadowData.m_uFlags & kGpuDirectionalShadowPcf3x3Bit) != 0u)
    {
      const float fTexelU = rShadowData.m_afBiasAndTexelSize[2];
      const float fTexelV = rShadowData.m_afBiasAndTexelSize[3];
      float fVisibility = 0.0f;
      for (int iY = -1; iY <= 1; ++iY)
      {
        for (int iX = -1; iX <= 1; ++iX)
        {
          const float fSampleU = std::clamp(v3UvDepth.m_fX + static_cast<float>(iX) * fTexelU, 0.0f, 1.0f);
          const float fSampleV = std::clamp(v3UvDepth.m_fY + static_cast<float>(iY) * fTexelV, 0.0f, 1.0f);
          const float fCasterDepth = SampleNearestDepth(fSampleU, fSampleV);
          fVisibility += (fBiasedReceiverDepth >= fCasterDepth) ? 1.0f : 0.0f;
        }
      }
      return fVisibility * (1.0f / 9.0f);
    }

    const float fCasterDepth = SampleNearestDepth(v3UvDepth.m_fX, v3UvDepth.m_fY);
    return (fBiasedReceiverDepth >= fCasterDepth) ? 1.0f : 0.0f;
  }

  bool CShadowDepthPass::Initialize(IRenderDevice &oDevice,
                                    Backend eBackend,
                                    const SShadowPassConfig &rConfig,
                                    std::string *pOutError)
  {
    Shutdown(oDevice);
    if (pOutError)
      pOutError->clear();

    m_oConfig = rConfig;
    m_oConfig.m_iResolution = std::clamp(rConfig.m_iResolution, kShadowMinResolution, kShadowMaxResolution);
    m_oConfig.m_fReceiverDepthBias = std::isfinite(rConfig.m_fReceiverDepthBias)
                                         ? std::max(0.0f, rConfig.m_fReceiverDepthBias)
                                         : 0.0015f;
    m_oConfig.m_fNormalOffsetBias = std::isfinite(rConfig.m_fNormalOffsetBias)
                                        ? std::max(0.0f, rConfig.m_fNormalOffsetBias)
                                        : 0.025f;

    if (eBackend == Backend::Metal)
    {
      m_oShader = oDevice.LoadShader("assets/shaders/shadow_depth.metal", "");
      m_oSkinnedShader = oDevice.LoadShader("assets/shaders/shadow_depth_skinned.metal", "");
    }
    else
    {
      m_oShader = oDevice.LoadShader("shaders/shadow_depth.vert.spv", "");
      m_oSkinnedShader = oDevice.LoadShader("shaders/shadow_depth_skinned.vert.spv", "");
    }

    if (!m_oShader || !m_oSkinnedShader)
    {
      SetError(pOutError, "CShadowDepthPass failed to load static or skinned depth-only shadow shader.");
      Shutdown(oDevice);
      return false;
    }

    m_aPipelines[static_cast<std::size_t>(EPipelineVariant::BackCull)] =
        oDevice.CreatePipeline3D(MakeShadowPipelineDesc(m_oShader, false, m_oConfig));
    m_aPipelines[static_cast<std::size_t>(EPipelineVariant::DoubleSided)] =
        oDevice.CreatePipeline3D(MakeShadowPipelineDesc(m_oShader, true, m_oConfig));

    m_aSkinnedPipelines[static_cast<std::size_t>(EPipelineVariant::BackCull)] =
        oDevice.CreatePipeline3D(MakeShadowSkinnedPipelineDesc(m_oSkinnedShader, false, m_oConfig));
    m_aSkinnedPipelines[static_cast<std::size_t>(EPipelineVariant::DoubleSided)] =
        oDevice.CreatePipeline3D(MakeShadowSkinnedPipelineDesc(m_oSkinnedShader, true, m_oConfig));

    for (const Pipeline3D &oPipe : m_aPipelines)
    {
      if (!oPipe)
      {
        SetError(pOutError, "CShadowDepthPass failed to create static depth-only 3D pipeline.");
        Shutdown(oDevice);
        return false;
      }
    }

    for (const Pipeline3D &oPipe : m_aSkinnedPipelines)
    {
      if (!oPipe)
      {
        SetError(pOutError, "CShadowDepthPass failed to create skinned depth-only 3D pipeline.");
        Shutdown(oDevice);
        return false;
      }
    }

    BufferDesc oInstanceDesc{};
    oInstanceDesc.size = kShadowMaxDrawsPerFrame * kRingMinAlignment;
    oInstanceDesc.usage = BufferUsage::Storage;
    oInstanceDesc.ring = true;
    m_oInstanceBuffer = oDevice.CreateBuffer(oInstanceDesc);

    BufferDesc oSkinningDesc{};
    oSkinningDesc.size = AlignUpU32(
        kSkinningDefaultMaxJointsPerFrame * static_cast<std::uint32_t>(sizeof(core::math::Mat4)),
        kRingMinAlignment);
    oSkinningDesc.usage = BufferUsage::Storage;
    oSkinningDesc.ring = true;
    m_oSkinningBuffer = oDevice.CreateBuffer(oSkinningDesc);

    if (!m_oInstanceBuffer || !m_oSkinningBuffer)
    {
      SetError(pOutError, "CShadowDepthPass failed to allocate per-frame storage ring buffers.");
      Shutdown(oDevice);
      return false;
    }

    SDepthTextureDesc oDepthDesc{};
    oDepthDesc.m_iWidth = m_oConfig.m_iResolution;
    oDepthDesc.m_iHeight = m_oConfig.m_iResolution;
    oDepthDesc.m_eFormat = DepthFormat::D32Float;
    oDepthDesc.m_eFilter = Filter::Nearest;
    oDepthDesc.m_bSampleable = true;
    oDepthDesc.m_pName = "DirectionalShadowMap";
    m_oShadowDepthMap = oDevice.CreateDepthTexture(oDepthDesc);
    if (!m_oShadowDepthMap)
    {
      SetError(pOutError, "CShadowDepthPass failed to create sampleable D32Float shadow depth texture.");
      Shutdown(oDevice);
      return false;
    }

    // Reserve frame submission array once so the render loop performs zero heap allocations.
    m_vctDrawItems.reserve(kShadowMaxDrawsPerFrame);
    m_m4LightViewProj = core::math::Mat4::Identity();
    m_pSkinningMatrices = nullptr;
    m_uSkinningMatrixCount = 0u;
    m_uLastFrameDrawCount = 0u;
    m_uLastFrameTriangleCount = 0u;
    m_bShadowActive = false;
    m_bInitialized = true;
    RebuildGpuShadowData();
    return true;
  }

  void CShadowDepthPass::Shutdown(IRenderDevice &oDevice)
  {
    for (Pipeline3D &oPipe : m_aPipelines)
    {
      if (oPipe)
        oDevice.DestroyPipeline3D(oPipe);
      oPipe = {};
    }

    for (Pipeline3D &oPipe : m_aSkinnedPipelines)
    {
      if (oPipe)
        oDevice.DestroyPipeline3D(oPipe);
      oPipe = {};
    }

    if (m_oShadowDepthMap)
      oDevice.DestroyTexture(m_oShadowDepthMap);
    if (m_oSkinningBuffer)
      oDevice.DestroyBuffer(m_oSkinningBuffer);
    if (m_oInstanceBuffer)
      oDevice.DestroyBuffer(m_oInstanceBuffer);
    if (m_oSkinnedShader)
      oDevice.DestroyShader(m_oSkinnedShader);
    if (m_oShader)
      oDevice.DestroyShader(m_oShader);

    m_oShadowDepthMap = {};
    m_oSkinningBuffer = {};
    m_oInstanceBuffer = {};
    m_oSkinnedShader = {};
    m_oShader = {};
    m_pSkinningMatrices = nullptr;
    m_uSkinningMatrixCount = 0u;
    m_vctDrawItems.clear();
    m_m4LightViewProj = core::math::Mat4::Identity();
    m_oGpuShadowData = MakeDisabledDirectionalShadowData();
    m_uLastFrameDrawCount = 0u;
    m_uLastFrameTriangleCount = 0u;
    m_bShadowActive = false;
    m_bInitialized = false;
  }

  bool CShadowDepthPass::ResizeShadowMap(IRenderDevice &oDevice, int iNewResolution, std::string *pOutError)
  {
    if (pOutError)
      pOutError->clear();
    if (!m_bInitialized)
    {
      SetError(pOutError, "CShadowDepthPass::ResizeShadowMap called before Initialize.");
      return false;
    }

    const int iClamped = std::clamp(iNewResolution, kShadowMinResolution, kShadowMaxResolution);
    if (m_oShadowDepthMap && m_oShadowDepthMap.width == iClamped && m_oShadowDepthMap.height == iClamped)
      return true;

    SDepthTextureDesc oDepthDesc{};
    oDepthDesc.m_iWidth = iClamped;
    oDepthDesc.m_iHeight = iClamped;
    oDepthDesc.m_eFormat = DepthFormat::D32Float;
    oDepthDesc.m_eFilter = Filter::Nearest;
    oDepthDesc.m_bSampleable = true;
    oDepthDesc.m_pName = "DirectionalShadowMap";

    Texture oNewMap = oDevice.CreateDepthTexture(oDepthDesc);
    if (!oNewMap)
    {
      SetError(pOutError, "CShadowDepthPass::ResizeShadowMap failed to create resized shadow depth texture.");
      return false;
    }

    if (m_oShadowDepthMap)
      oDevice.DestroyTexture(m_oShadowDepthMap);

    m_oShadowDepthMap = oNewMap;
    m_oConfig.m_iResolution = iClamped;
    RebuildGpuShadowData();
    return true;
  }

  void CShadowDepthPass::BeginPass(const core::math::Mat4 &rLightViewProj, bool bDirectionalShadowEnabled) noexcept
  {
    m_vctDrawItems.clear();
    m_pSkinningMatrices = nullptr;
    m_uSkinningMatrixCount = 0u;
    m_m4LightViewProj = rLightViewProj;
    m_bShadowActive = bDirectionalShadowEnabled && m_bInitialized && static_cast<bool>(m_oShadowDepthMap);
    RebuildGpuShadowData();
  }

  void CShadowDepthPass::BeginPass(const SGpuLightSceneData &rLightScene,
                                   const SDirectionalShadowFrustumDesc &rFrustumDesc) noexcept
  {
    const bool bDirEnabled = (rLightScene.m_uFlags & kGpuLightSceneDirectionalEnabledBit) != 0u;
    const bool bCastsShadows = rLightScene.m_oDirectionalLight.m_afColorFlags[3] > 0.5f;
    if (!bDirEnabled || !bCastsShadows)
    {
      BeginPass(core::math::Mat4::Identity(), false);
      return;
    }

    SDirectionalShadowFrustumDesc oDesc = rFrustumDesc;
    if (m_oShadowDepthMap.width > 0)
      oDesc.m_uShadowMapResolution = static_cast<std::uint32_t>(m_oShadowDepthMap.width);

    const core::math::Vec3 v3DirToLight(rLightScene.m_oDirectionalLight.m_afDirectionIntensity[0],
                                        rLightScene.m_oDirectionalLight.m_afDirectionIntensity[1],
                                        rLightScene.m_oDirectionalLight.m_afDirectionIntensity[2]);
    BeginPass(ComputeDirectionalLightViewProj(v3DirToLight, oDesc), true);
  }

  void CShadowDepthPass::SetSkinningPalette(const core::math::Mat4 *pMatrices, std::uint32_t uMatrixCount) noexcept
  {
    m_pSkinningMatrices = (pMatrices != nullptr && uMatrixCount > 0u) ? pMatrices : nullptr;
    m_uSkinningMatrixCount = (m_pSkinningMatrices != nullptr) ? uMatrixCount : 0u;
  }

  bool CShadowDepthPass::SubmitDraw(const SShadowDrawItem &rItem) noexcept
  {
    if (!rItem.m_bCastShadows)
      return true;
    if (m_vctDrawItems.size() >= kShadowMaxDrawsPerFrame)
      return false;
    if (!rItem.m_oVertices.buffer || !rItem.m_oIndices.buffer || rItem.m_uIndexCount == 0u)
      return false;
    m_vctDrawItems.push_back(rItem);
    return true;
  }

  RGResourceHandle CShadowDepthPass::AddToRenderGraph(CRenderGraph &rGraph, const char *pPassName)
  {
    if (!m_bInitialized || !m_oShadowDepthMap)
      return {};

    const RGResourceHandle hShadowMap = rGraph.ImportDepthTexture(
        "DirectionalShadowMap", m_oShadowDepthMap, EResourceState::ShaderRead, EResourceState::ShaderRead);

    rGraph.AddPass(
        pPassName ? pPassName : "DirectionalShadowPass",
        [hShadowMap](CRGPassBuilder &oBuilder) {
          oBuilder.WriteDepth(hShadowMap, ELoadOp::Clear, kReverseZClearDepth, EStoreOp::Store);
        },
        [this](IRenderDevice &oDev, const CRGPassContext &) { Execute(oDev); });

    return hShadowMap;
  }

  void CShadowDepthPass::Execute(IRenderDevice &oDevice)
  {
    m_uLastFrameDrawCount = 0u;
    m_uLastFrameTriangleCount = 0u;
    if (!m_bInitialized || !m_bShadowActive || m_vctDrawItems.empty())
      return;

    SShadowPushConstants oPush{};
    std::memcpy(oPush.m_afLightViewProj, m_m4LightViewProj.Data(), sizeof(oPush.m_afLightViewProj));

    bool bHasSkinnedDraw = false;
    for (const SShadowDrawItem &rItem : m_vctDrawItems)
    {
      if (rItem.m_bSkinned)
      {
        bHasSkinnedDraw = true;
        break;
      }
    }

    std::uint32_t uUploadedSkinMatrices = 0u;
    if (m_pSkinningMatrices != nullptr && m_uSkinningMatrixCount > 0u)
    {
      uUploadedSkinMatrices = std::min(m_uSkinningMatrixCount, kSkinningDefaultMaxJointsPerFrame);
      const std::uint32_t uSkinBytes = uUploadedSkinMatrices * static_cast<std::uint32_t>(sizeof(core::math::Mat4));
      const RingAllocation oSkinAlloc = oDevice.RingAllocate(m_oSkinningBuffer, uSkinBytes, 16u);
      if (oSkinAlloc)
      {
        std::memcpy(oSkinAlloc.pData, m_pSkinningMatrices, uSkinBytes);
        oDevice.BindStorageBuffer(kShadowSkinningStorageSlot, {oSkinAlloc.buffer, oSkinAlloc.offset, oSkinAlloc.size});
      }
      else
      {
        uUploadedSkinMatrices = 0u;
      }
    }
    else if (bHasSkinnedDraw)
    {
      const core::math::Mat4 m4Identity = core::math::Mat4::Identity();
      const RingAllocation oSkinAlloc =
          oDevice.RingAllocate(m_oSkinningBuffer, static_cast<std::uint32_t>(sizeof(core::math::Mat4)), 16u);
      if (oSkinAlloc)
      {
        std::memcpy(oSkinAlloc.pData, m4Identity.Data(), sizeof(core::math::Mat4));
        oDevice.BindStorageBuffer(kShadowSkinningStorageSlot, {oSkinAlloc.buffer, oSkinAlloc.offset, oSkinAlloc.size});
        uUploadedSkinMatrices = 1u;
      }
    }

    std::uint64_t uBoundPipelineId = 0u;
    for (const SShadowDrawItem &rItem : m_vctDrawItems)
    {
      const RingAllocation oInstanceAlloc =
          oDevice.RingAllocate(m_oInstanceBuffer, static_cast<std::uint32_t>(sizeof(core::math::Mat4)), 16u);
      if (!oInstanceAlloc)
        break;
      std::memcpy(oInstanceAlloc.pData, rItem.m_m4WorldMatrix.Data(), sizeof(core::math::Mat4));

      const Pipeline3D *pTable = rItem.m_bSkinned ? m_aSkinnedPipelines : m_aPipelines;
      const Pipeline3D oPipeline =
          rItem.m_bDoubleSided ? pTable[static_cast<std::size_t>(EPipelineVariant::DoubleSided)]
                               : pTable[static_cast<std::size_t>(EPipelineVariant::BackCull)];
      if (oPipeline.id != uBoundPipelineId)
      {
        oDevice.BindPipeline3D(oPipeline);
        uBoundPipelineId = oPipeline.id;
      }

      oDevice.BindStorageBuffer(kShadowInstanceStorageSlot,
                                {oInstanceAlloc.buffer, oInstanceAlloc.offset, oInstanceAlloc.size});

      if (rItem.m_bSkinned && uUploadedSkinMatrices > 0u && rItem.m_uSkinningOffset < uUploadedSkinMatrices)
      {
        const std::uint32_t uMaxRemaining = uUploadedSkinMatrices - rItem.m_uSkinningOffset;
        oPush.m_uSkinningOffset = rItem.m_uSkinningOffset;
        oPush.m_uSkinningJointCount = std::min(rItem.m_uSkinningJointCount, uMaxRemaining);
      }
      else
      {
        oPush.m_uSkinningOffset = 0u;
        oPush.m_uSkinningJointCount = 0u;
      }
      oDevice.SetPushConstants(&oPush, static_cast<std::uint32_t>(sizeof(SShadowPushConstants)));

      DrawIndexedDesc oDraw{};
      oDraw.vertices = rItem.m_oVertices;
      oDraw.indices = rItem.m_oIndices;
      oDraw.indexType = rItem.m_eIndexType;
      oDraw.indexCount = rItem.m_uIndexCount;
      oDraw.instanceCount = 1u;
      oDraw.baseVertex = rItem.m_iBaseVertex;
      oDevice.DrawIndexed(oDraw);
      ++m_uLastFrameDrawCount;
      m_uLastFrameTriangleCount += static_cast<std::uint64_t>(rItem.m_uIndexCount / 3u);
    }
  }

  void CShadowDepthPass::SetBiasParameters(float fReceiverDepthBias,
                                           float fNormalOffsetBias,
                                           bool bEnablePcf3x3) noexcept
  {
    m_oConfig.m_fReceiverDepthBias = std::isfinite(fReceiverDepthBias) ? std::max(0.0f, fReceiverDepthBias) : 0.0f;
    m_oConfig.m_fNormalOffsetBias = std::isfinite(fNormalOffsetBias) ? std::max(0.0f, fNormalOffsetBias) : 0.0f;
    m_oConfig.m_bEnablePcf3x3 = bEnablePcf3x3;
    RebuildGpuShadowData();
  }

  void CShadowDepthPass::RebuildGpuShadowData() noexcept
  {
    if (!m_bShadowActive || !m_oShadowDepthMap)
    {
      m_oGpuShadowData = MakeDisabledDirectionalShadowData();
      return;
    }

    std::memcpy(m_oGpuShadowData.m_afLightViewProj, m_m4LightViewProj.Data(),
                sizeof(m_oGpuShadowData.m_afLightViewProj));

    const int iWidth = std::max(1, m_oShadowDepthMap.width);
    const int iHeight = std::max(1, m_oShadowDepthMap.height);
    m_oGpuShadowData.m_afBiasAndTexelSize[0] = m_oConfig.m_fReceiverDepthBias;
    m_oGpuShadowData.m_afBiasAndTexelSize[1] = m_oConfig.m_fNormalOffsetBias;
    m_oGpuShadowData.m_afBiasAndTexelSize[2] = 1.0f / static_cast<float>(iWidth);
    m_oGpuShadowData.m_afBiasAndTexelSize[3] = 1.0f / static_cast<float>(iHeight);
    m_oGpuShadowData.m_uShadowMapBindlessIndex = m_oShadowDepthMap.bindlessIndex;
    m_oGpuShadowData.m_uFlags =
        kGpuDirectionalShadowEnabledBit | (m_oConfig.m_bEnablePcf3x3 ? kGpuDirectionalShadowPcf3x3Bit : 0u);
    m_oGpuShadowData.m_uShadowMapWidth = static_cast<std::uint32_t>(iWidth);
    m_oGpuShadowData.m_uShadowMapHeight = static_cast<std::uint32_t>(iHeight);
  }
} // namespace render
