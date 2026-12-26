#include "render/PbrSphereDemo.h"

#include "assets/MaterialLoader.h"
#include "assets/TextureLoader.h"
#include "core/math/Mat4.h"
#include "render/ImGuiPass.h"

#include <cmath>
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

    constexpr const char *kDefaultSphereMaterials[] = {
        "materials/rubber_rough.mat",
        "materials/default_white.mat",
        "materials/emissive_teal.mat",
        "materials/copper.mat",
        "materials/gold_mirror.mat",
    };
  } // namespace

  bool CPbrSphereDemo::Initialize(IRenderDevice &oDevice,
                                  Backend eBackend,
                                  std::string_view sAssetRoot,
                                  std::string *pOutError)
  {
    Shutdown(oDevice);
    if (pOutError)
      pOutError->clear();

    if (!oDevice.SupportsBindless())
    {
      SetError(pOutError, "CPbrSphereDemo requires a Bindless-capable render device.");
      return false;
    }

    m_oAssetManager.SetAssetRoot(sAssetRoot);
    (void)m_oAssetManager.RegisterLoader<assets::MaterialAsset>(
        assets::kExtMat, std::make_unique<assets::CMaterialLoader>());
    (void)assets::CTextureLoader::RegisterDefaultExtensions(m_oAssetManager);

    if (!m_oMaterialSystem.Initialize(oDevice))
    {
      SetError(pOutError, "CPbrSphereDemo failed to initialize CMaterialBindlessSystem.");
      Shutdown(oDevice);
      return false;
    }

    if (!m_oPbrPass.Initialize(oDevice, eBackend, pOutError))
    {
      Shutdown(oDevice);
      return false;
    }

    const assets::MeshAsset oSphereMesh = GenerateUvSphereMesh(0.75f, 40u, 20u);
    if (oSphereMesh.IsEmpty() || oSphereMesh.m_vctIndices.empty())
    {
      SetError(pOutError, "CPbrSphereDemo failed to generate procedural UV sphere.");
      Shutdown(oDevice);
      return false;
    }

    BufferDesc oVbDesc{};
    oVbDesc.size = static_cast<std::uint32_t>(oSphereMesh.m_vctVertices.size() * sizeof(assets::MeshVertex));
    oVbDesc.usage = BufferUsage::Vertex;
    oVbDesc.ring = false;
    oVbDesc.initialData = oSphereMesh.m_vctVertices.data();
    m_oSphereVertexBuffer = oDevice.CreateBuffer(oVbDesc);

    BufferDesc oIbDesc{};
    oIbDesc.size = static_cast<std::uint32_t>(oSphereMesh.m_vctIndices.size() * sizeof(std::uint32_t));
    oIbDesc.usage = BufferUsage::Index;
    oIbDesc.ring = false;
    oIbDesc.initialData = oSphereMesh.m_vctIndices.data();
    m_oSphereIndexBuffer = oDevice.CreateBuffer(oIbDesc);

    if (!m_oSphereVertexBuffer || !m_oSphereIndexBuffer)
    {
      SetError(pOutError, "CPbrSphereDemo failed to create sphere vertex/index buffers.");
      Shutdown(oDevice);
      return false;
    }
    m_uSphereIndexCount = oSphereMesh.IndexCount();

    constexpr std::size_t uMaterialCount = sizeof(kDefaultSphereMaterials) / sizeof(kDefaultSphereMaterials[0]);
    m_vctSpheres.reserve(uMaterialCount);
    const float fSpacing = 2.0f;
    const float fHalfSpan = 0.5f * static_cast<float>(uMaterialCount - 1u) * fSpacing;

    for (std::size_t i = 0u; i < uMaterialCount; ++i)
    {
      assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
      const scene::MaterialHandle hMat =
          m_oAssetManager.Load<assets::MaterialAsset>(kDefaultSphereMaterials[i], &eStatus);
      const assets::MaterialAsset *pLoadedMat = m_oAssetManager.Get(hMat);

      SSphereEntry oEntry{};
      if (hMat.IsValid() && pLoadedMat && pLoadedMat->IsValid())
      {
        oEntry.m_oMaterial = *pLoadedMat;
      }
      else
      {
        // Deterministic fallback if a .mat file is absent in a custom asset root.
        oEntry.m_oMaterial.Reset();
        oEntry.m_oMaterial.m_sName = kDefaultSphereMaterials[i];
        const float fT = static_cast<float>(i) / static_cast<float>(uMaterialCount - 1u);
        oEntry.m_oMaterial.m_fMetallicFactor = fT;
        oEntry.m_oMaterial.m_fRoughnessFactor = 1.0f - 0.85f * fT;
      }

      if (!m_oMaterialSystem.ResolveMaterial(oDevice, m_oAssetManager, oEntry.m_oMaterial, oEntry.m_oGpuMaterial,
                                             pOutError))
      {
        Shutdown(oDevice);
        return false;
      }

      oEntry.m_v3Position = core::math::Vec3(-fHalfSpan + static_cast<float>(i) * fSpacing, 0.0f, 0.0f);
      m_vctSpheres.push_back(oEntry);
    }

    m_oLightScene = MakeDefaultPbrLightScene();
    m_oCamera.SetTarget(core::math::Vec3(0.0f, 0.0f, 0.0f));
    m_oCamera.SetDistance(8.5f);
    m_uTotalDrawCount = 0u;
    m_fElapsedSeconds = 0.0f;
    m_bInitialized = true;
    return true;
  }

  void CPbrSphereDemo::Shutdown(IRenderDevice &oDevice)
  {
    m_oRenderGraph.ReleaseTransientResources(oDevice);
    m_oRenderGraph.Reset();
    m_oPbrPass.Shutdown(oDevice);

    if (m_oSphereIndexBuffer)
      oDevice.DestroyBuffer(m_oSphereIndexBuffer);
    if (m_oSphereVertexBuffer)
      oDevice.DestroyBuffer(m_oSphereVertexBuffer);

    m_oMaterialSystem.Shutdown(oDevice);
    m_oAssetManager.UnloadAll();

    m_oSphereIndexBuffer = {};
    m_oSphereVertexBuffer = {};
    m_vctSpheres.clear();
    m_uSphereIndexCount = 0u;
    m_uTotalDrawCount = 0u;
    m_fElapsedSeconds = 0.0f;
    m_bInitialized = false;
  }

  bool CPbrSphereDemo::RenderFrame(IRenderDevice &oDevice, float fDeltaSeconds, CImGuiPass *pImGuiPass)
  {
    if (!m_bInitialized)
      return false;

    const bool bUseImGui = (pImGuiPass != nullptr && pImGuiPass->IsInitialized());
    const bool bAllowMouseInput = !bUseImGui || !pImGuiPass->WantCaptureMouse();
    const bool bAllowKeyboardInput = !bUseImGui || !pImGuiPass->WantCaptureKeyboard();
    m_oCamera.Update(fDeltaSeconds, oDevice, bAllowMouseInput, bAllowKeyboardInput);

    m_fElapsedSeconds += std::max(0.0f, fDeltaSeconds);
    const float fLightAngle = 0.6f + m_fElapsedSeconds * 0.45f;
    SetDirectionalLight(m_oLightScene,
                        core::math::Vec3(std::cos(fLightAngle) * 0.75f, 0.65f, std::sin(fLightAngle) * 0.75f),
                        core::math::Vec3(1.0f, 0.98f, 0.94f), 3.4f, true);

    const int iWidth = oDevice.GetScreenWidth();
    const int iHeight = oDevice.GetScreenHeight();
    const float fAspect =
        (iWidth > 0 && iHeight > 0) ? (static_cast<float>(iWidth) / static_cast<float>(iHeight)) : 1.0f;
    const core::math::Mat4 m4ViewProj = m_oCamera.GetViewProjectionMatrix(fAspect);
    const core::math::Vec3 v3Eye = m_oCamera.GetEyePosition();

    m_oPbrPass.BeginPass(m_oLightScene, m4ViewProj, v3Eye);
    for (const SSphereEntry &rSphere : m_vctSpheres)
    {
      const std::uint32_t uMatIdx = m_oPbrPass.AddMaterial(rSphere.m_oGpuMaterial);
      if (uMatIdx == kInvalidBindlessIndex)
        break;

      SPbrDrawItem oItem{};
      oItem.m_oVertices = {m_oSphereVertexBuffer, 0u, m_oSphereVertexBuffer.size};
      oItem.m_oIndices = {m_oSphereIndexBuffer, 0u, m_oSphereIndexBuffer.size};
      oItem.m_eIndexType = IndexType::U32;
      oItem.m_uIndexCount = m_uSphereIndexCount;
      oItem.m_m4WorldMatrix = core::math::Mat4::Translate(rSphere.m_v3Position);
      oItem.m_uMaterialIndex = uMatIdx;
      oItem.m_eAlphaMode = rSphere.m_oMaterial.m_eAlphaMode;
      oItem.m_bDoubleSided = rSphere.m_oMaterial.m_bDoubleSided;
      (void)m_oPbrPass.SubmitDraw(oItem);
    }

    m_oRenderGraph.Reset();
    const RGResourceHandle hBackbuffer =
        m_oRenderGraph.ImportBackbuffer("Backbuffer", EResourceState::Present, EResourceState::Present);
    const RGResourceHandle hDepth =
        m_oRenderGraph.ImportDepthTexture("MainDepth", {}, EResourceState::Undefined, EResourceState::Undefined);

    m_oPbrPass.AddToRenderGraph(m_oRenderGraph, hBackbuffer, hDepth, ELoadOp::Clear, Color{16, 20, 28, 255},
                                ELoadOp::Clear, "PbrSpherePass");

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
    if (bExecuted)
      m_uTotalDrawCount += m_oPbrPass.GetLastFrameDrawCount();
    if (bUseImGui)
      pImGuiPass->EndFrameIfUnused();
    return bExecuted;
  }
} // namespace render
