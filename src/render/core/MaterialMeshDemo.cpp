#include "render/MaterialMeshDemo.h"

#include "render/ImGuiPass.h"

#include "assets/FbxMeshImporter.h"
#if !defined(ENGINE_DISABLE_GLTF_IMPORTER)
#include "assets/GltfMeshImporter.h"
#endif
#include "assets/MaterialLoader.h"
#include "assets/ObjMeshImporter.h"
#include "assets/TextureLoader.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <memory>

namespace render
{
  namespace
  {
    void SetError(std::string *pOutError, const std::string &sMessage)
    {
      if (pOutError)
        *pOutError = sMessage;
    }
  } // namespace

  bool CMaterialMeshDemo::Initialize(IRenderDevice &oDevice,
                                     Backend eBackend,
                                     std::string_view sAssetRoot,
                                     std::string_view sMeshVirtualPath,
                                     std::string_view sMaterialVirtualPath,
                                     std::string *pOutError)
  {
    Shutdown(oDevice);
    if (pOutError)
      pOutError->clear();

    if (!oDevice.SupportsBindless())
    {
      SetError(pOutError, "Render device does not support Bindless textures.");
      return false;
    }

    m_oAssetManager.SetAssetRoot(sAssetRoot);
    (void)m_oAssetManager.RegisterLoader<assets::MeshAsset>(
        assets::kExtObj, std::make_unique<assets::CObjMeshImporter>());
    (void)m_oAssetManager.RegisterLoader<assets::MeshAsset>(
        assets::kExtFbx, std::make_unique<assets::CFbxMeshImporter>());
#if !defined(ENGINE_DISABLE_GLTF_IMPORTER)
    (void)m_oAssetManager.RegisterLoader<assets::MeshAsset>(
        assets::kExtGltf, std::make_unique<assets::CGltfMeshImporter>());
    (void)m_oAssetManager.RegisterLoader<assets::MeshAsset>(
        assets::kExtGlb, std::make_unique<assets::CGltfMeshImporter>());
#endif
    (void)m_oAssetManager.RegisterLoader<assets::MaterialAsset>(
        assets::kExtMat, std::make_unique<assets::CMaterialLoader>());
    (void)assets::CTextureLoader::RegisterDefaultExtensions(m_oAssetManager);

    assets::EAssetLoadStatus eMeshStatus = assets::EAssetLoadStatus::LoadFailed;
    const scene::MeshHandle hMesh = m_oAssetManager.Load<assets::MeshAsset>(sMeshVirtualPath, &eMeshStatus);
    const assets::MeshAsset *pMesh = m_oAssetManager.Get(hMesh);
    if (!hMesh.IsValid() || !pMesh || pMesh->IsEmpty() || pMesh->m_vctIndices.empty())
    {
      SetError(pOutError, "Failed to load mesh asset.");
      Shutdown(oDevice);
      return false;
    }

    assets::EAssetLoadStatus eMatStatus = assets::EAssetLoadStatus::LoadFailed;
    const scene::MaterialHandle hMat = m_oAssetManager.Load<assets::MaterialAsset>(sMaterialVirtualPath, &eMatStatus);
    const assets::MaterialAsset *pMat = m_oAssetManager.Get(hMat);
    if (!hMat.IsValid() || !pMat || !pMat->IsValid())
    {
      SetError(pOutError, "Failed to load .mat material asset.");
      Shutdown(oDevice);
      return false;
    }

    if (!m_oMaterialSystem.Initialize(oDevice))
    {
      SetError(pOutError, "Failed to initialize CMaterialBindlessSystem.");
      Shutdown(oDevice);
      return false;
    }

    m_oResolvedMaterial = *pMat;
    if (!m_oMaterialSystem.ResolveMaterial(oDevice, m_oAssetManager, m_oResolvedMaterial, m_oGpuMaterialData,
                                           pOutError))
    {
      Shutdown(oDevice);
      return false;
    }

    if (eBackend == Backend::Metal)
      m_oShader = oDevice.LoadShader("assets/shaders/material_mesh.metal", "assets/shaders/material_mesh.metal");
    else
      m_oShader = oDevice.LoadShader("shaders/material_mesh.vert.spv", "shaders/material_mesh.frag.spv");

    if (!m_oShader)
    {
      SetError(pOutError, "Failed to load material_mesh shader.");
      Shutdown(oDevice);
      return false;
    }

    BufferDesc oVbDesc{};
    oVbDesc.size = static_cast<std::uint32_t>(pMesh->m_vctVertices.size() * sizeof(assets::MeshVertex));
    oVbDesc.usage = BufferUsage::Vertex;
    oVbDesc.ring = false;
    oVbDesc.initialData = pMesh->m_vctVertices.data();
    m_oVertexBuffer = oDevice.CreateBuffer(oVbDesc);

    BufferDesc oIbDesc{};
    oIbDesc.size = static_cast<std::uint32_t>(pMesh->m_vctIndices.size() * sizeof(std::uint32_t));
    oIbDesc.usage = BufferUsage::Index;
    oIbDesc.ring = false;
    oIbDesc.initialData = pMesh->m_vctIndices.data();
    m_oIndexBuffer = oDevice.CreateBuffer(oIbDesc);

    BufferDesc oInstanceDesc{};
    oInstanceDesc.size = kRingMinAlignment;
    oInstanceDesc.usage = BufferUsage::Storage;
    oInstanceDesc.ring = true;
    m_oInstanceBuffer = oDevice.CreateBuffer(oInstanceDesc);

    BufferDesc oMaterialDesc{};
    oMaterialDesc.size = kRingMinAlignment;
    oMaterialDesc.usage = BufferUsage::Storage;
    oMaterialDesc.ring = true;
    m_oMaterialBuffer = oDevice.CreateBuffer(oMaterialDesc);

    PipelineDesc3D oPipeDesc{};
    oPipeDesc.shader = m_oShader;
    oPipeDesc.vertexStride = static_cast<std::uint32_t>(sizeof(assets::MeshVertex));
    oPipeDesc.attributeCount = 4;
    oPipeDesc.attributes[0] = {0, VertexFormat::Float3, static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v3Position))};
    oPipeDesc.attributes[1] = {1, VertexFormat::Float3, static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v3Normal))};
    oPipeDesc.attributes[2] = {2, VertexFormat::Float2, static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v2Uv))};
    oPipeDesc.attributes[3] = {3, VertexFormat::Float4, static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v4Tangent))};
    oPipeDesc.depth = {DepthFormat::D32Float, true, m_oResolvedMaterial.m_eAlphaMode != assets::EMaterialAlphaMode::Blend,
                       CompareOp::GreaterOrEqual};
    oPipeDesc.raster = {
        m_oResolvedMaterial.m_bDoubleSided ? CullMode::None : CullMode::Back,
        false,
        m_oResolvedMaterial.m_eAlphaMode == assets::EMaterialAlphaMode::Blend ? BlendMode::Alpha : BlendMode::Opaque};
    m_oPipeline = oDevice.CreatePipeline3D(oPipeDesc);

    if (!m_oVertexBuffer || !m_oIndexBuffer || !m_oInstanceBuffer || !m_oMaterialBuffer || !m_oPipeline)
    {
      SetError(pOutError, "Failed to allocate GPU buffers or 3D pipeline for CMaterialMeshDemo.");
      Shutdown(oDevice);
      return false;
    }

    m_uVertexCount = pMesh->VertexCount();
    m_uIndexCount = pMesh->IndexCount();
    m_uDrawCount = 0u;

    // Frame the orbital camera around the mesh's local AABB.
    if (pMesh->m_oLocalBounds.IsValid())
    {
      const core::math::Vec3 v3Center = pMesh->m_oLocalBounds.Center();
      const core::math::Vec3 v3Extents = pMesh->m_oLocalBounds.Extents();
      const float fRadius = std::sqrt(v3Extents.m_fX * v3Extents.m_fX +
                                      v3Extents.m_fY * v3Extents.m_fY +
                                      v3Extents.m_fZ * v3Extents.m_fZ);
      m_oCamera.SetTarget(v3Center);
      m_oCamera.SetDistance(std::max(1.8f, fRadius * 2.6f));
    }

    m_bInitialized = true;
    return true;
  }

  void CMaterialMeshDemo::Shutdown(IRenderDevice &oDevice)
  {
    m_oRenderGraph.ReleaseTransientResources(oDevice);
    m_oRenderGraph.Reset();

    if (m_oPipeline)
      oDevice.DestroyPipeline3D(m_oPipeline);
    if (m_oMaterialBuffer)
      oDevice.DestroyBuffer(m_oMaterialBuffer);
    if (m_oInstanceBuffer)
      oDevice.DestroyBuffer(m_oInstanceBuffer);
    if (m_oIndexBuffer)
      oDevice.DestroyBuffer(m_oIndexBuffer);
    if (m_oVertexBuffer)
      oDevice.DestroyBuffer(m_oVertexBuffer);
    if (m_oShader)
      oDevice.DestroyShader(m_oShader);

    m_oMaterialSystem.Shutdown(oDevice);
    m_oAssetManager.UnloadAll();

    m_oPipeline = {};
    m_oMaterialBuffer = {};
    m_oInstanceBuffer = {};
    m_oIndexBuffer = {};
    m_oVertexBuffer = {};
    m_oShader = {};
    m_oResolvedMaterial.Reset();
    m_oGpuMaterialData = {};
    m_uVertexCount = 0u;
    m_uIndexCount = 0u;
    m_bInitialized = false;
  }

  bool CMaterialMeshDemo::RenderFrame(IRenderDevice &oDevice, float fDeltaSeconds, CImGuiPass *pImGuiPass)
  {
    if (!m_bInitialized)
      return false;

    const bool bUseImGui = (pImGuiPass != nullptr && pImGuiPass->IsInitialized());
    const bool bAllowMouseInput = !bUseImGui || !pImGuiPass->WantCaptureMouse();
    const bool bAllowKeyboardInput = !bUseImGui || !pImGuiPass->WantCaptureKeyboard();
    m_oCamera.Update(fDeltaSeconds, oDevice, bAllowMouseInput, bAllowKeyboardInput);

    const int iWidth = oDevice.GetScreenWidth();
    const int iHeight = oDevice.GetScreenHeight();
    const float fAspect =
        (iWidth > 0 && iHeight > 0) ? (static_cast<float>(iWidth) / static_cast<float>(iHeight)) : 1.0f;
    const core::math::Mat4 m4ViewProj = m_oCamera.GetViewProjectionMatrix(fAspect);
    const core::math::Vec3 v3Eye = m_oCamera.GetEyePosition();

    m_oRenderGraph.Reset();
    const RGResourceHandle hBackbuffer =
        m_oRenderGraph.ImportBackbuffer("Backbuffer", EResourceState::Present, EResourceState::Present);
    const RGResourceHandle hDepth =
        m_oRenderGraph.ImportDepthTexture("MainDepth", {}, EResourceState::Undefined, EResourceState::Undefined);

    m_oRenderGraph.AddPass(
        "MaterialMeshPass",
        [hBackbuffer, hDepth](CRGPassBuilder &oBuilder) {
          oBuilder.WriteColor(hBackbuffer, ELoadOp::Clear, Color{20, 24, 32, 255}, EStoreOp::Store);
          oBuilder.WriteDepth(hDepth, ELoadOp::Clear, kReverseZClearDepth, EStoreOp::DontCare);
        },
        [this, m4ViewProj, v3Eye](IRenderDevice &oDev, const CRGPassContext &) {
          const RingAllocation oInstanceAlloc = oDev.RingAllocate(m_oInstanceBuffer, sizeof(core::math::Mat4), 16);
          const RingAllocation oMaterialAlloc = oDev.RingAllocate(m_oMaterialBuffer, sizeof(SGpuMaterialData), 16);
          if (!oInstanceAlloc || !oMaterialAlloc)
            return;

          const core::math::Mat4 m4Model = core::math::Mat4::Identity();
          std::memcpy(oInstanceAlloc.pData, m4Model.Data(), sizeof(core::math::Mat4));
          std::memcpy(oMaterialAlloc.pData, &m_oGpuMaterialData, sizeof(SGpuMaterialData));

          SPushConstants oPush{};
          std::memcpy(oPush.m_afViewProj, m4ViewProj.Data(), sizeof(oPush.m_afViewProj));
          oPush.m_afCameraPos[0] = v3Eye.m_fX;
          oPush.m_afCameraPos[1] = v3Eye.m_fY;
          oPush.m_afCameraPos[2] = v3Eye.m_fZ;
          oPush.m_uMaterialIndex = 0u;

          oDev.BindPipeline3D(m_oPipeline);
          oDev.BindStorageBuffer(0, {oInstanceAlloc.buffer, oInstanceAlloc.offset, oInstanceAlloc.size});
          oDev.BindStorageBuffer(1, {oMaterialAlloc.buffer, oMaterialAlloc.offset, oMaterialAlloc.size});
          oDev.SetPushConstants(&oPush, sizeof(SPushConstants));

          DrawIndexedDesc oDraw{};
          oDraw.vertices = {m_oVertexBuffer, 0, m_oVertexBuffer.size};
          oDraw.indices = {m_oIndexBuffer, 0, m_oIndexBuffer.size};
          oDraw.indexType = IndexType::U32;
          oDraw.indexCount = m_uIndexCount;
          oDraw.instanceCount = 1;
          oDraw.baseVertex = 0;
          oDev.DrawIndexed(oDraw);
          ++m_uDrawCount;
        });

    if (bUseImGui)
    {
      if (pImGuiPass->BeginFrame(oDevice, fDeltaSeconds))
        pImGuiPass->AddToRenderGraph(m_oRenderGraph, hBackbuffer, "ImGuiPass");
    }

    if (!m_oRenderGraph.Compile())
    {
      if (bUseImGui)
        pImGuiPass->EndFrameIfUnused();
      return false;
    }

    const bool bExecuted = m_oRenderGraph.Execute(oDevice);
    if (bUseImGui)
      pImGuiPass->EndFrameIfUnused();
    return bExecuted;
  }
} // namespace render
