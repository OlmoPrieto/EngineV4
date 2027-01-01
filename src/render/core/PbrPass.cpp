#include "render/PbrPass.h"

#include "core/math/MathCommon.h"
#include "render/SkinningSystem.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace render
{
  namespace
  {
    void SetError(std::string *pOutError, const std::string &sMessage)
    {
      if (pOutError)
        *pOutError = sMessage;
    }

    [[nodiscard]] constexpr std::uint32_t AlignUpU32(std::uint32_t uValue, std::uint32_t uAlignment) noexcept
    {
      return (uValue + (uAlignment - 1u)) & ~(uAlignment - 1u);
    }

    [[nodiscard]] PipelineDesc3D MakePbrPipelineDesc(Shader oShader, bool bAlphaBlend, bool bDoubleSided) noexcept
    {
      PipelineDesc3D oDesc{};
      oDesc.shader = oShader;
      oDesc.vertexStride = static_cast<std::uint32_t>(sizeof(assets::MeshVertex));
      oDesc.attributeCount = 4u;
      oDesc.attributes[0] = {0u, VertexFormat::Float3,
                             static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v3Position))};
      oDesc.attributes[1] = {1u, VertexFormat::Float3,
                             static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v3Normal))};
      oDesc.attributes[2] = {2u, VertexFormat::Float2,
                             static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v2Uv))};
      oDesc.attributes[3] = {3u, VertexFormat::Float4,
                             static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v4Tangent))};
      oDesc.depth = {DepthFormat::D32Float, true, !bAlphaBlend, CompareOp::GreaterOrEqual};
      oDesc.raster = {bDoubleSided ? CullMode::None : CullMode::Back, false,
                      bAlphaBlend ? BlendMode::Alpha : BlendMode::Opaque};
      return oDesc;
    }

    [[nodiscard]] PipelineDesc3D MakePbrSkinnedPipelineDesc(Shader oShader,
                                                            bool bAlphaBlend,
                                                            bool bDoubleSided) noexcept
    {
      PipelineDesc3D oDesc{};
      oDesc.shader = oShader;
      oDesc.vertexStride = static_cast<std::uint32_t>(sizeof(assets::SkinnedMeshVertex));
      oDesc.attributeCount = 6u;
      oDesc.attributes[0] = {0u, VertexFormat::Float3,
                             static_cast<std::uint32_t>(offsetof(assets::SkinnedMeshVertex, m_v3Position))};
      oDesc.attributes[1] = {1u, VertexFormat::Float3,
                             static_cast<std::uint32_t>(offsetof(assets::SkinnedMeshVertex, m_v3Normal))};
      oDesc.attributes[2] = {2u, VertexFormat::Float2,
                             static_cast<std::uint32_t>(offsetof(assets::SkinnedMeshVertex, m_v2Uv))};
      oDesc.attributes[3] = {3u, VertexFormat::Float4,
                             static_cast<std::uint32_t>(offsetof(assets::SkinnedMeshVertex, m_v4Tangent))};
      oDesc.attributes[4] = {4u, VertexFormat::UShort4,
                             static_cast<std::uint32_t>(offsetof(assets::SkinnedMeshVertex, m_auJoints))};
      oDesc.attributes[5] = {5u, VertexFormat::Float4,
                             static_cast<std::uint32_t>(offsetof(assets::SkinnedMeshVertex, m_v4Weights))};
      oDesc.depth = {DepthFormat::D32Float, true, !bAlphaBlend, CompareOp::GreaterOrEqual};
      oDesc.raster = {bDoubleSided ? CullMode::None : CullMode::Back, false,
                      bAlphaBlend ? BlendMode::Alpha : BlendMode::Opaque};
      return oDesc;
    }
  } // namespace

  assets::MeshAsset GenerateUvSphereMesh(float fRadius,
                                         std::uint32_t uLongitudeSegments,
                                         std::uint32_t uLatitudeSegments)
  {
    const float fSafeRadius = std::max(fRadius, 1e-4f);
    const std::uint32_t uSlices = std::max(uLongitudeSegments, 3u);
    const std::uint32_t uStacks = std::max(uLatitudeSegments, 2u);

    assets::MeshAsset oMesh;

    const std::uint32_t uRingVertices = uSlices + 1u;
    const std::uint32_t uVertexCount = (uStacks + 1u) * uRingVertices;
    const std::uint32_t uIndexCount = uStacks * uSlices * 6u;
    oMesh.m_vctVertices.reserve(uVertexCount);
    oMesh.m_vctIndices.reserve(uIndexCount);

    for (std::uint32_t uStack = 0u; uStack <= uStacks; ++uStack)
    {
      const float fV = static_cast<float>(uStack) / static_cast<float>(uStacks);
      // Phi goes from 0 (+Y north pole) to Pi (-Y south pole).
      const float fPhi = fV * core::math::kPi;
      const float fSinPhi = std::sin(fPhi);
      const float fCosPhi = std::cos(fPhi);

      for (std::uint32_t uSlice = 0u; uSlice <= uSlices; ++uSlice)
      {
        const float fU = static_cast<float>(uSlice) / static_cast<float>(uSlices);
        const float fTheta = fU * core::math::kTwoPi;
        const float fSinTheta = std::sin(fTheta);
        const float fCosTheta = std::cos(fTheta);

        // Right-Handed Y-Up unit sphere coordinates.
        const core::math::Vec3 v3Normal(fSinPhi * fCosTheta, fCosPhi, fSinPhi * fSinTheta);
        const core::math::Vec3 v3Pos = v3Normal * fSafeRadius;

        // Tangent along increasing theta (dP/dTheta normalized): (-sinTheta, 0, cosTheta).
        // Orthogonal to v3Normal everywhere (including poles).
        const core::math::Vec3 v3Tangent(-fSinTheta, 0.0f, fCosTheta);

        assets::MeshVertex oVtx{};
        oVtx.m_v3Position = v3Pos;
        oVtx.m_v3Normal = v3Normal;
        oVtx.m_v2Uv = core::math::Vec2(fU, fV);
        oVtx.m_v4Tangent = core::math::Vec4(v3Tangent.m_fX, v3Tangent.m_fY, v3Tangent.m_fZ, 1.0f);
        oMesh.m_vctVertices.push_back(oVtx);
      }
    }

    // CCW winding when viewed from outside the sphere in Right-Handed Y-Up coordinates.
    for (std::uint32_t uStack = 0u; uStack < uStacks; ++uStack)
    {
      for (std::uint32_t uSlice = 0u; uSlice < uSlices; ++uSlice)
      {
        const std::uint32_t uI0 = uStack * uRingVertices + uSlice;
        const std::uint32_t uI1 = uI0 + 1u;
        const std::uint32_t uI2 = uI0 + uRingVertices;
        const std::uint32_t uI3 = uI2 + 1u;

        oMesh.m_vctIndices.push_back(uI0);
        oMesh.m_vctIndices.push_back(uI1);
        oMesh.m_vctIndices.push_back(uI2);

        oMesh.m_vctIndices.push_back(uI1);
        oMesh.m_vctIndices.push_back(uI3);
        oMesh.m_vctIndices.push_back(uI2);
      }
    }

    oMesh.RecalculateBounds();
    return oMesh;
  }

  assets::MeshAsset GeneratePlaneMesh(float fWidth,
                                      float fDepth,
                                      std::uint32_t uSubdivisionsX,
                                      std::uint32_t uSubdivisionsZ)
  {
    const float fSafeWidth = std::max(fWidth, 1e-4f);
    const float fSafeDepth = std::max(fDepth, 1e-4f);
    const std::uint32_t uCols = std::max(uSubdivisionsX, 1u);
    const std::uint32_t uRows = std::max(uSubdivisionsZ, 1u);

    assets::MeshAsset oMesh;
    const std::uint32_t uVertCols = uCols + 1u;
    const std::uint32_t uVertRows = uRows + 1u;
    oMesh.m_vctVertices.reserve(uVertCols * uVertRows);
    oMesh.m_vctIndices.reserve(uCols * uRows * 6u);

    const float fHalfWidth = 0.5f * fSafeWidth;
    const float fHalfDepth = 0.5f * fSafeDepth;

    for (std::uint32_t uZ = 0u; uZ <= uRows; ++uZ)
    {
      const float fV = static_cast<float>(uZ) / static_cast<float>(uRows);
      const float fPosZ = -fHalfDepth + fV * fSafeDepth;

      for (std::uint32_t uX = 0u; uX <= uCols; ++uX)
      {
        const float fU = static_cast<float>(uX) / static_cast<float>(uCols);
        const float fPosX = -fHalfWidth + fU * fSafeWidth;

        assets::MeshVertex oVtx{};
        oVtx.m_v3Position = core::math::Vec3(fPosX, 0.0f, fPosZ);
        oVtx.m_v3Normal = core::math::Vec3(0.0f, 1.0f, 0.0f);
        oVtx.m_v2Uv = core::math::Vec2(fU, fV);
        oVtx.m_v4Tangent = core::math::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
        oMesh.m_vctVertices.push_back(oVtx);
      }
    }

    // CCW winding when viewed from +Y in Right-Handed Y-Up coordinates.
    for (std::uint32_t uZ = 0u; uZ < uRows; ++uZ)
    {
      for (std::uint32_t uX = 0u; uX < uCols; ++uX)
      {
        const std::uint32_t uI0 = uZ * uVertCols + uX;
        const std::uint32_t uI1 = uI0 + 1u;
        const std::uint32_t uI2 = uI0 + uVertCols;
        const std::uint32_t uI3 = uI2 + 1u;

        oMesh.m_vctIndices.push_back(uI0);
        oMesh.m_vctIndices.push_back(uI2);
        oMesh.m_vctIndices.push_back(uI1);

        oMesh.m_vctIndices.push_back(uI1);
        oMesh.m_vctIndices.push_back(uI2);
        oMesh.m_vctIndices.push_back(uI3);
      }
    }

    oMesh.RecalculateBounds();
    return oMesh;
  }

  bool CPbrPass::Initialize(IRenderDevice &oDevice, Backend eBackend, std::string *pOutError)
  {
    Shutdown(oDevice);
    if (pOutError)
      pOutError->clear();

    if (eBackend == Backend::Metal)
    {
      m_oShader = oDevice.LoadShader("assets/shaders/pbr.metal", "assets/shaders/pbr.metal");
      m_oSkinnedShader = oDevice.LoadShader("assets/shaders/pbr_skinned.metal", "assets/shaders/pbr.metal");
    }
    else
    {
      m_oShader = oDevice.LoadShader("shaders/pbr.vert.spv", "shaders/pbr.frag.spv");
      m_oSkinnedShader = oDevice.LoadShader("shaders/pbr_skinned.vert.spv", "shaders/pbr.frag.spv");
    }

    if (!m_oShader || !m_oSkinnedShader)
    {
      SetError(pOutError, "CPbrPass failed to load static or skinned PBR shader.");
      Shutdown(oDevice);
      return false;
    }

    m_aPipelines[static_cast<std::size_t>(EPipelineVariant::OpaqueBackCull)] =
        oDevice.CreatePipeline3D(MakePbrPipelineDesc(m_oShader, false, false));
    m_aPipelines[static_cast<std::size_t>(EPipelineVariant::OpaqueDoubleSided)] =
        oDevice.CreatePipeline3D(MakePbrPipelineDesc(m_oShader, false, true));
    m_aPipelines[static_cast<std::size_t>(EPipelineVariant::BlendBackCull)] =
        oDevice.CreatePipeline3D(MakePbrPipelineDesc(m_oShader, true, false));
    m_aPipelines[static_cast<std::size_t>(EPipelineVariant::BlendDoubleSided)] =
        oDevice.CreatePipeline3D(MakePbrPipelineDesc(m_oShader, true, true));

    m_aSkinnedPipelines[static_cast<std::size_t>(EPipelineVariant::OpaqueBackCull)] =
        oDevice.CreatePipeline3D(MakePbrSkinnedPipelineDesc(m_oSkinnedShader, false, false));
    m_aSkinnedPipelines[static_cast<std::size_t>(EPipelineVariant::OpaqueDoubleSided)] =
        oDevice.CreatePipeline3D(MakePbrSkinnedPipelineDesc(m_oSkinnedShader, false, true));
    m_aSkinnedPipelines[static_cast<std::size_t>(EPipelineVariant::BlendBackCull)] =
        oDevice.CreatePipeline3D(MakePbrSkinnedPipelineDesc(m_oSkinnedShader, true, false));
    m_aSkinnedPipelines[static_cast<std::size_t>(EPipelineVariant::BlendDoubleSided)] =
        oDevice.CreatePipeline3D(MakePbrSkinnedPipelineDesc(m_oSkinnedShader, true, true));

    for (const Pipeline3D &oPipe : m_aPipelines)
    {
      if (!oPipe)
      {
        SetError(pOutError, "CPbrPass failed to create one or more static 3D pipelines.");
        Shutdown(oDevice);
        return false;
      }
    }

    for (const Pipeline3D &oPipe : m_aSkinnedPipelines)
    {
      if (!oPipe)
      {
        SetError(pOutError, "CPbrPass failed to create one or more skinned 3D pipelines.");
        Shutdown(oDevice);
        return false;
      }
    }

    BufferDesc oInstanceDesc{};
    oInstanceDesc.size = kPbrMaxDrawsPerFrame * kRingMinAlignment;
    oInstanceDesc.usage = BufferUsage::Storage;
    oInstanceDesc.ring = true;
    m_oInstanceBuffer = oDevice.CreateBuffer(oInstanceDesc);

    BufferDesc oMaterialDesc{};
    oMaterialDesc.size = AlignUpU32(kPbrMaxMaterialsPerFrame * static_cast<std::uint32_t>(sizeof(SGpuMaterialData)),
                                    kRingMinAlignment);
    oMaterialDesc.usage = BufferUsage::Storage;
    oMaterialDesc.ring = true;
    m_oMaterialBuffer = oDevice.CreateBuffer(oMaterialDesc);

    BufferDesc oLightDesc{};
    oLightDesc.size = AlignUpU32(static_cast<std::uint32_t>(sizeof(SGpuLightSceneData)), kRingMinAlignment);
    oLightDesc.usage = BufferUsage::Storage;
    oLightDesc.ring = true;
    m_oLightBuffer = oDevice.CreateBuffer(oLightDesc);

    BufferDesc oShadowDesc{};
    oShadowDesc.size = AlignUpU32(static_cast<std::uint32_t>(sizeof(SGpuDirectionalShadowData)), kRingMinAlignment);
    oShadowDesc.usage = BufferUsage::Storage;
    oShadowDesc.ring = true;
    m_oShadowBuffer = oDevice.CreateBuffer(oShadowDesc);

    BufferDesc oSkinningDesc{};
    oSkinningDesc.size = AlignUpU32(
        kSkinningDefaultMaxJointsPerFrame * static_cast<std::uint32_t>(sizeof(core::math::Mat4)),
        kRingMinAlignment);
    oSkinningDesc.usage = BufferUsage::Storage;
    oSkinningDesc.ring = true;
    m_oSkinningBuffer = oDevice.CreateBuffer(oSkinningDesc);

    if (!m_oInstanceBuffer || !m_oMaterialBuffer || !m_oLightBuffer || !m_oShadowBuffer || !m_oSkinningBuffer)
    {
      SetError(pOutError, "CPbrPass failed to allocate per-frame storage ring buffers.");
      Shutdown(oDevice);
      return false;
    }

    if (!oDevice.SupportsBindless())
    {
      m_oFallbackWhite = oDevice.CreateTexture(ImageData{1, 1, {255u, 255u, 255u, 255u}});
      m_oFallbackNormal = oDevice.CreateTexture(ImageData{1, 1, {128u, 128u, 255u, 255u}});
      if (!m_oFallbackWhite || !m_oFallbackNormal)
      {
        SetError(pOutError, "CPbrPass failed to create non-bindless 1x1 fallback textures.");
        Shutdown(oDevice);
        return false;
      }
    }

    // Reserve frame submission arrays once so the render loop performs zero heap allocations.
    m_vctMaterials.reserve(kPbrMaxMaterialsPerFrame);
    m_vctDrawItems.reserve(kPbrMaxDrawsPerFrame);
    m_oCullBounds.Reserve(kPbrMaxDrawsPerFrame);
    m_oFrustumCuller.Reserve(kPbrMaxDrawsPerFrame);
    m_vctCullItemMap.reserve(kPbrMaxDrawsPerFrame);
    m_oLightScene = MakeDefaultPbrLightScene();
    m_oShadowData = MakeDisabledDirectionalShadowData();
    m_oShadowDepthFallback = {};
    m_pSkinningMatrices = nullptr;
    m_uSkinningMatrixCount = 0u;
    m_uLastFrameDrawCount = 0u;
    m_uLastFrameCulledDrawCount = 0u;
    m_bInitialized = true;
    return true;
  }

  void CPbrPass::Shutdown(IRenderDevice &oDevice)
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

    if (m_oFallbackNormal)
      oDevice.DestroyTexture(m_oFallbackNormal);
    if (m_oFallbackWhite)
      oDevice.DestroyTexture(m_oFallbackWhite);
    if (m_oSkinningBuffer)
      oDevice.DestroyBuffer(m_oSkinningBuffer);
    if (m_oShadowBuffer)
      oDevice.DestroyBuffer(m_oShadowBuffer);
    if (m_oLightBuffer)
      oDevice.DestroyBuffer(m_oLightBuffer);
    if (m_oMaterialBuffer)
      oDevice.DestroyBuffer(m_oMaterialBuffer);
    if (m_oInstanceBuffer)
      oDevice.DestroyBuffer(m_oInstanceBuffer);
    if (m_oSkinnedShader)
      oDevice.DestroyShader(m_oSkinnedShader);
    if (m_oShader)
      oDevice.DestroyShader(m_oShader);

    m_oFallbackNormal = {};
    m_oFallbackWhite = {};
    m_oShadowDepthFallback = {};
    m_oSkinningBuffer = {};
    m_oShadowBuffer = {};
    m_oLightBuffer = {};
    m_oMaterialBuffer = {};
    m_oInstanceBuffer = {};
    m_oSkinnedShader = {};
    m_oShader = {};
    m_oShadowData = MakeDisabledDirectionalShadowData();
    m_pSkinningMatrices = nullptr;
    m_uSkinningMatrixCount = 0u;
    m_vctMaterials.clear();
    m_vctDrawItems.clear();
    m_oCullBounds.Clear();
    m_vctCullItemMap.clear();
    m_pCullJobSystem = nullptr;
    m_uLastFrameDrawCount = 0u;
    m_uLastFrameCulledDrawCount = 0u;
    m_bFrustumCullingEnabled = false;
    m_bInitialized = false;
  }

  void CPbrPass::BeginPass(const SGpuLightSceneData &rLightScene,
                           const core::math::Mat4 &rViewProj,
                           const core::math::Vec3 &rCameraPos) noexcept
  {
    m_oLightScene = rLightScene;
    m_oShadowData = MakeDisabledDirectionalShadowData();
    m_oShadowDepthFallback = {};
    m_m4ViewProj = rViewProj;
    m_v3CameraPos = rCameraPos;
    m_pSkinningMatrices = nullptr;
    m_uSkinningMatrixCount = 0u;
    m_vctMaterials.clear();
    m_vctDrawItems.clear();
  }

  void CPbrPass::SetDirectionalShadowData(const SGpuDirectionalShadowData &rShadowData,
                                          Texture oShadowDepthFallback) noexcept
  {
    m_oShadowData = rShadowData;
    m_oShadowDepthFallback = oShadowDepthFallback;
  }

  void CPbrPass::SetSkinningPalette(const core::math::Mat4 *pMatrices, std::uint32_t uMatrixCount) noexcept
  {
    m_pSkinningMatrices = (pMatrices != nullptr && uMatrixCount > 0u) ? pMatrices : nullptr;
    m_uSkinningMatrixCount = (m_pSkinningMatrices != nullptr) ? uMatrixCount : 0u;
  }

  void CPbrPass::SetFrustumCullingEnabled(bool bEnabled, core::jobs::CJobSystem *pJobSystem) noexcept
  {
    m_bFrustumCullingEnabled = bEnabled;
    m_pCullJobSystem = pJobSystem;
  }

  std::uint32_t CPbrPass::AddMaterial(const SGpuMaterialData &rMaterial) noexcept
  {
    if (m_vctMaterials.size() >= kPbrMaxMaterialsPerFrame)
      return kInvalidBindlessIndex;
    const std::uint32_t uIndex = static_cast<std::uint32_t>(m_vctMaterials.size());
    m_vctMaterials.push_back(rMaterial);
    return uIndex;
  }

  bool CPbrPass::SubmitDraw(const SPbrDrawItem &rItem) noexcept
  {
    if (m_vctDrawItems.size() >= kPbrMaxDrawsPerFrame)
      return false;
    if (!rItem.m_oVertices.buffer || !rItem.m_oIndices.buffer || rItem.m_uIndexCount == 0u)
      return false;
    m_vctDrawItems.push_back(rItem);
    return true;
  }

  void CPbrPass::AddToRenderGraph(CRenderGraph &rGraph,
                                  RGResourceHandle hColorTarget,
                                  RGResourceHandle hDepthTarget,
                                  ELoadOp eColorLoadOp,
                                  Color oClearColor,
                                  ELoadOp eDepthLoadOp,
                                  const char *pPassName,
                                  RGResourceHandle hShadowDepthRead,
                                  EStoreOp eDepthStoreOp)
  {
    rGraph.AddPass(
        pPassName ? pPassName : "PbrPass",
        [hColorTarget, hDepthTarget, eColorLoadOp, oClearColor, eDepthLoadOp,
         hShadowDepthRead, eDepthStoreOp](CRGPassBuilder &oBuilder) {
          if (hShadowDepthRead)
            oBuilder.Read(hShadowDepthRead, EResourceState::ShaderRead);
          oBuilder.WriteColor(hColorTarget, eColorLoadOp, oClearColor, EStoreOp::Store);
          oBuilder.WriteDepth(hDepthTarget, eDepthLoadOp, kReverseZClearDepth, eDepthStoreOp);
        },
        [this](IRenderDevice &oDev, const CRGPassContext &) { Execute(oDev); });
  }

  Pipeline3D CPbrPass::SelectPipeline(assets::EMaterialAlphaMode eAlphaMode,
                                      bool bDoubleSided,
                                      bool bSkinned) const noexcept
  {
    const Pipeline3D *pTable = bSkinned ? m_aSkinnedPipelines : m_aPipelines;
    const bool bBlend = (eAlphaMode == assets::EMaterialAlphaMode::Blend);
    if (bBlend)
    {
      return bDoubleSided ? pTable[static_cast<std::size_t>(EPipelineVariant::BlendDoubleSided)]
                          : pTable[static_cast<std::size_t>(EPipelineVariant::BlendBackCull)];
    }
    return bDoubleSided ? pTable[static_cast<std::size_t>(EPipelineVariant::OpaqueDoubleSided)]
                        : pTable[static_cast<std::size_t>(EPipelineVariant::OpaqueBackCull)];
  }

  void CPbrPass::Execute(IRenderDevice &oDevice)
  {
    m_uLastFrameDrawCount = 0u;
    m_uLastFrameSubmittedDrawCount = static_cast<std::uint32_t>(m_vctDrawItems.size());
    m_uLastFrameCulledDrawCount = 0u;
    m_uLastFrameTriangleCount = 0u;
    m_uLastFrameCulledTriangleCount = 0u;
    if (!m_bInitialized || m_vctDrawItems.empty() || m_vctMaterials.empty())
      return;

    bool bHasCullResults = false;
    if (m_bFrustumCullingEnabled)
    {
      m_oCullBounds.Clear();
      m_vctCullItemMap.resize(m_vctDrawItems.size());
      for (std::size_t uIdx = 0u; uIdx < m_vctDrawItems.size(); ++uIdx)
      {
        if (m_vctDrawItems[uIdx].m_bHasWorldBounds)
        {
          m_vctCullItemMap[uIdx] = m_oCullBounds.Count();
          m_oCullBounds.Add(m_vctDrawItems[uIdx].m_oWorldBounds);
        }
        else
        {
          m_vctCullItemMap[uIdx] = UINT32_MAX;
        }
      }

      if (!m_oCullBounds.Empty())
      {
        const SCullFrustum oFrustum = SCullFrustum::FromViewProj(m_m4ViewProj, true);
        m_oFrustumCuller.CullSoA(oFrustum, m_oCullBounds, m_pCullJobSystem, false);
        bHasCullResults = true;
      }
    }

    // Upload the entire material table SSBO once per pass (slot 1).
    const std::uint32_t uMaterialBytes =
        static_cast<std::uint32_t>(m_vctMaterials.size() * sizeof(SGpuMaterialData));
    const RingAllocation oMaterialAlloc = oDevice.RingAllocate(m_oMaterialBuffer, uMaterialBytes, 16u);
    if (!oMaterialAlloc)
      return;
    std::memcpy(oMaterialAlloc.pData, m_vctMaterials.data(), uMaterialBytes);

    // Upload the per-frame light scene SSBO once per pass (slot 2).
    const RingAllocation oLightAlloc =
        oDevice.RingAllocate(m_oLightBuffer, static_cast<std::uint32_t>(sizeof(SGpuLightSceneData)), 16u);
    if (!oLightAlloc)
      return;
    std::memcpy(oLightAlloc.pData, &m_oLightScene, sizeof(SGpuLightSceneData));

    // Upload the per-frame directional shadow SSBO once per pass (slot 3).
    const RingAllocation oShadowAlloc =
        oDevice.RingAllocate(m_oShadowBuffer, static_cast<std::uint32_t>(sizeof(SGpuDirectionalShadowData)), 16u);
    if (!oShadowAlloc)
      return;
    std::memcpy(oShadowAlloc.pData, &m_oShadowData, sizeof(SGpuDirectionalShadowData));

    oDevice.BindStorageBuffer(kPbrMaterialStorageSlot,
                              {oMaterialAlloc.buffer, oMaterialAlloc.offset, oMaterialAlloc.size});
    oDevice.BindStorageBuffer(kPbrLightStorageSlot, {oLightAlloc.buffer, oLightAlloc.offset, oLightAlloc.size});
    oDevice.BindStorageBuffer(kPbrShadowStorageSlot, {oShadowAlloc.buffer, oShadowAlloc.offset, oShadowAlloc.size});

    // Upload the frame's flat GPU skinning matrix palette once per pass (slot 4) if present or needed.
    bool bHasSkinnedDraw = false;
    for (const SPbrDrawItem &rItem : m_vctDrawItems)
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
        oDevice.BindStorageBuffer(kPbrSkinningStorageSlot, {oSkinAlloc.buffer, oSkinAlloc.offset, oSkinAlloc.size});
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
        oDevice.BindStorageBuffer(kPbrSkinningStorageSlot, {oSkinAlloc.buffer, oSkinAlloc.offset, oSkinAlloc.size});
        uUploadedSkinMatrices = 1u;
      }
    }

    SPbrPushConstants oPush{};
    std::memcpy(oPush.m_afViewProj, m_m4ViewProj.Data(), sizeof(oPush.m_afViewProj));
    oPush.m_afCameraPos[0] = m_v3CameraPos.m_fX;
    oPush.m_afCameraPos[1] = m_v3CameraPos.m_fY;
    oPush.m_afCameraPos[2] = m_v3CameraPos.m_fZ;

    const bool bUseBindless = oDevice.SupportsBindless();
    if (!bUseBindless)
    {
      const Texture oShadowTex = m_oShadowDepthFallback ? m_oShadowDepthFallback : m_oFallbackWhite;
      if (oShadowTex)
        oDevice.BindTexture3D(kPbrMaterialTextureSlotCount, oShadowTex);
    }
    std::uint64_t auBoundTextureIds[kPbrMaterialTextureSlotCount]{};
    std::uint64_t uBoundPipelineId = 0u;
    const std::uint32_t uMaterialCount = static_cast<std::uint32_t>(m_vctMaterials.size());

    for (std::size_t uItemIdx = 0u; uItemIdx < m_vctDrawItems.size(); ++uItemIdx)
    {
      const SPbrDrawItem &rItem = m_vctDrawItems[uItemIdx];
      if (rItem.m_uMaterialIndex >= uMaterialCount)
        continue;

      if (bHasCullResults)
      {
        const std::uint32_t uCullIdx = m_vctCullItemMap[uItemIdx];
        if (uCullIdx != UINT32_MAX && !m_oFrustumCuller.IsVisible(uCullIdx))
        {
          ++m_uLastFrameCulledDrawCount;
          m_uLastFrameCulledTriangleCount += static_cast<std::uint64_t>(rItem.m_uIndexCount / 3u);
          continue;
        }
      }

      const RingAllocation oInstanceAlloc =
          oDevice.RingAllocate(m_oInstanceBuffer, static_cast<std::uint32_t>(sizeof(core::math::Mat4)), 16u);
      if (!oInstanceAlloc)
        break;
      std::memcpy(oInstanceAlloc.pData, rItem.m_m4WorldMatrix.Data(), sizeof(core::math::Mat4));

      const Pipeline3D oPipeline = SelectPipeline(rItem.m_eAlphaMode, rItem.m_bDoubleSided, rItem.m_bSkinned);
      if (oPipeline.id != uBoundPipelineId)
      {
        oDevice.BindPipeline3D(oPipeline);
        uBoundPipelineId = oPipeline.id;
      }

      if (!bUseBindless)
      {
        for (std::uint32_t uSlot = 0u; uSlot < kPbrMaterialTextureSlotCount; ++uSlot)
        {
          Texture oTex = rItem.m_oTextures.m_aTextures[uSlot];
          if (!oTex)
            oTex = (uSlot == 3u) ? m_oFallbackNormal : m_oFallbackWhite;
          if (oTex.id != auBoundTextureIds[uSlot])
          {
            oDevice.BindTexture3D(uSlot, oTex);
            auBoundTextureIds[uSlot] = oTex.id;
          }
        }
      }

      oDevice.BindStorageBuffer(kPbrInstanceStorageSlot,
                                {oInstanceAlloc.buffer, oInstanceAlloc.offset, oInstanceAlloc.size});

      oPush.m_uMaterialIndex = rItem.m_uMaterialIndex;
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
      oDevice.SetPushConstants(&oPush, static_cast<std::uint32_t>(sizeof(SPbrPushConstants)));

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
} // namespace render
