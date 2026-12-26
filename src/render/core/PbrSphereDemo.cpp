#include "render/PbrSphereDemo.h"

#include "assets/MaterialLoader.h"
#include "assets/TextureLoader.h"
#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "render/ImGuiPass.h"
#include "scene/Light.h"
#include "scene/SceneComponents.h"

#include <algorithm>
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

    struct SPointLightPreset
    {
      core::math::Vec3 m_v3Color;
      float m_fIntensity;
      float m_fRange;
      float m_fOrbitRadiusX;
      float m_fOrbitRadiusZ;
      float m_fHeightBase;
      float m_fHeightAmp;
      float m_fPhaseOffset;
      float m_fAngularSpeed;
    };

    constexpr SPointLightPreset kDefaultPointLights[] = {
        {core::math::Vec3(1.00f, 0.45f, 0.15f), 14.0f, 9.0f, 5.2f, 2.4f, 1.3f, 0.55f, 0.00f, 0.70f},
        {core::math::Vec3(0.15f, 0.75f, 1.00f), 14.0f, 9.0f, 5.2f, 2.4f, 1.1f, 0.65f, 1.05f, 0.70f},
        {core::math::Vec3(0.95f, 0.20f, 0.75f), 12.0f, 8.5f, 4.6f, 2.8f, 0.45f, 0.35f, 2.10f, -0.55f},
        {core::math::Vec3(0.25f, 1.00f, 0.45f), 12.0f, 8.5f, 4.6f, 2.8f, 1.5f, 0.45f, 3.14f, 0.60f},
        {core::math::Vec3(1.00f, 0.85f, 0.30f), 11.0f, 8.0f, 3.8f, 3.0f, 0.60f, 0.35f, 4.20f, -0.65f},
        {core::math::Vec3(0.45f, 0.40f, 1.00f), 13.0f, 9.0f, 5.5f, 2.2f, 0.8f, 0.60f, 5.24f, 0.50f},
    };

    constexpr float kGroundPlaneY = -0.75f;
  } // namespace

  bool CPbrSphereDemo::Initialize(IRenderDevice &oDevice,
                                  Backend eBackend,
                                  std::string_view sAssetRoot,
                                  std::string *pOutError)
  {
    Shutdown(oDevice);
    if (pOutError)
      pOutError->clear();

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

    SShadowPassConfig oShadowConfig{};
    oShadowConfig.m_iResolution = kShadowDefaultResolution;
    oShadowConfig.m_fReceiverDepthBias = 0.0015f;
    oShadowConfig.m_fNormalOffsetBias = 0.025f;
    oShadowConfig.m_bEnablePcf3x3 = true;
    if (!m_oShadowPass.Initialize(oDevice, eBackend, oShadowConfig, pOutError))
    {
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

    const assets::MeshAsset oPlaneMesh = GeneratePlaneMesh(24.0f, 24.0f, 1u, 1u);
    if (oPlaneMesh.IsEmpty() || oPlaneMesh.m_vctIndices.empty())
    {
      SetError(pOutError, "CPbrSphereDemo failed to generate ground plane mesh.");
      Shutdown(oDevice);
      return false;
    }

    BufferDesc oPlaneVbDesc{};
    oPlaneVbDesc.size = static_cast<std::uint32_t>(oPlaneMesh.m_vctVertices.size() * sizeof(assets::MeshVertex));
    oPlaneVbDesc.usage = BufferUsage::Vertex;
    oPlaneVbDesc.ring = false;
    oPlaneVbDesc.initialData = oPlaneMesh.m_vctVertices.data();
    m_oPlaneVertexBuffer = oDevice.CreateBuffer(oPlaneVbDesc);

    BufferDesc oPlaneIbDesc{};
    oPlaneIbDesc.size = static_cast<std::uint32_t>(oPlaneMesh.m_vctIndices.size() * sizeof(std::uint32_t));
    oPlaneIbDesc.usage = BufferUsage::Index;
    oPlaneIbDesc.ring = false;
    oPlaneIbDesc.initialData = oPlaneMesh.m_vctIndices.data();
    m_oPlaneIndexBuffer = oDevice.CreateBuffer(oPlaneIbDesc);

    if (!m_oPlaneVertexBuffer || !m_oPlaneIndexBuffer)
    {
      SetError(pOutError, "CPbrSphereDemo failed to create ground plane vertex/index buffers.");
      Shutdown(oDevice);
      return false;
    }
    m_uPlaneIndexCount = oPlaneMesh.IndexCount();

    m_oGroundPlane = {};
    m_oGroundPlane.m_oMaterial.Reset();
    m_oGroundPlane.m_oMaterial.m_sName = "GroundPlane";
    m_oGroundPlane.m_oMaterial.m_v4AlbedoFactor = core::math::Vec4(0.58f, 0.60f, 0.64f, 1.0f);
    m_oGroundPlane.m_oMaterial.m_fMetallicFactor = 0.0f;
    m_oGroundPlane.m_oMaterial.m_fRoughnessFactor = 0.85f;
    m_oGroundPlane.m_v3Position = core::math::Vec3(0.0f, kGroundPlaneY, 0.0f);
    if (!m_oMaterialSystem.ResolveMaterial(oDevice, m_oAssetManager, m_oGroundPlane.m_oMaterial,
                                           m_oGroundPlane.m_oGpuMaterial, pOutError,
                                           &m_oGroundPlane.m_oTextures))
    {
      Shutdown(oDevice);
      return false;
    }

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
                                             pOutError, &oEntry.m_oTextures))
      {
        Shutdown(oDevice);
        return false;
      }

      oEntry.m_v3Position = core::math::Vec3(-fHalfSpan + static_cast<float>(i) * fSpacing, 0.0f, 0.0f);
      m_vctSpheres.push_back(oEntry);
    }

    // Initialize ECS registry and spawn 1 directional light + 6 colored orbiting point lights (F3-02).
    m_oRegistry.Clear();
    scene::RegisterSceneComponents(m_oRegistry);
    constexpr std::size_t uPointLightCount = sizeof(kDefaultPointLights) / sizeof(kDefaultPointLights[0]);
    m_oTransformHierarchy.Reserve(static_cast<std::uint32_t>(uPointLightCount + 4u), 8u);

    m_hDirectionalLightEntity = m_oRegistry.CreateEntity();
    m_oRegistry.Emplace<scene::Transform>(m_hDirectionalLightEntity);
    m_oRegistry.Emplace<scene::Light>(
        m_hDirectionalLightEntity,
        scene::Light::MakeDirectional(core::math::Vec3(1.0f, 0.98f, 0.94f), 2.4f, true));

    m_vctPointLights.reserve(uPointLightCount);
    for (std::size_t i = 0u; i < uPointLightCount; ++i)
    {
      const SPointLightPreset &rPreset = kDefaultPointLights[i];
      const ecs::Entity hEntity = m_oRegistry.CreateEntity();
      m_oRegistry.Emplace<scene::Transform>(hEntity);
      m_oRegistry.Emplace<scene::Light>(
          hEntity, scene::Light::MakePoint(rPreset.m_v3Color, rPreset.m_fIntensity, rPreset.m_fRange, false));

      SPointLightOrbit oOrbit{};
      oOrbit.m_hEntity = hEntity;
      oOrbit.m_fOrbitRadiusX = rPreset.m_fOrbitRadiusX;
      oOrbit.m_fOrbitRadiusZ = rPreset.m_fOrbitRadiusZ;
      oOrbit.m_fHeightBase = rPreset.m_fHeightBase;
      oOrbit.m_fHeightAmp = rPreset.m_fHeightAmp;
      oOrbit.m_fPhaseOffset = rPreset.m_fPhaseOffset;
      oOrbit.m_fAngularSpeed = rPreset.m_fAngularSpeed;
      m_vctPointLights.push_back(oOrbit);
    }

    m_oCamera.SetTarget(core::math::Vec3(0.0f, 0.0f, 0.0f));
    m_oCamera.SetDistance(8.5f);
    m_uTotalDrawCount = 0u;
    m_fElapsedSeconds = 0.0f;
    UpdateEcsLights();
    m_bInitialized = true;
    return true;
  }

  void CPbrSphereDemo::Shutdown(IRenderDevice &oDevice)
  {
    m_oRenderGraph.ReleaseTransientResources(oDevice);
    m_oRenderGraph.Reset();
    m_oPbrPass.Shutdown(oDevice);
    m_oShadowPass.Shutdown(oDevice);

    if (m_oPlaneIndexBuffer)
      oDevice.DestroyBuffer(m_oPlaneIndexBuffer);
    if (m_oPlaneVertexBuffer)
      oDevice.DestroyBuffer(m_oPlaneVertexBuffer);
    if (m_oSphereIndexBuffer)
      oDevice.DestroyBuffer(m_oSphereIndexBuffer);
    if (m_oSphereVertexBuffer)
      oDevice.DestroyBuffer(m_oSphereVertexBuffer);

    m_oMaterialSystem.Shutdown(oDevice);
    m_oAssetManager.UnloadAll();

    m_oRegistry.Clear();
    m_hDirectionalLightEntity = ecs::Entity::Invalid();
    m_vctPointLights.clear();
    m_oLastLightSyncStats = {};

    m_oPlaneIndexBuffer = {};
    m_oPlaneVertexBuffer = {};
    m_oGroundPlane = {};
    m_uPlaneIndexCount = 0u;
    m_oSphereIndexBuffer = {};
    m_oSphereVertexBuffer = {};
    m_vctSpheres.clear();
    m_uSphereIndexCount = 0u;
    m_uTotalDrawCount = 0u;
    m_fElapsedSeconds = 0.0f;
    m_bInitialized = false;
  }

  void CPbrSphereDemo::UpdateEcsLights() noexcept
  {
    // Rotate directional light gently around Y while pitching downward (~-38 degrees).
    if (scene::Transform *pDirTr = m_oRegistry.TryGet<scene::Transform>(m_hDirectionalLightEntity))
    {
      const float fYaw = 0.6f + m_fElapsedSeconds * 0.35f;
      const core::math::Quat qYaw =
          core::math::Quat::FromAxisAngle(core::math::Vec3(0.0f, 1.0f, 0.0f), fYaw);
      const core::math::Quat qPitch =
          core::math::Quat::FromAxisAngle(core::math::Vec3(1.0f, 0.0f, 0.0f), -0.66f);
      scene::CTransformHierarchy::SetLocalRotation(*pDirTr, (qYaw * qPitch).Normalize());
    }

    // Orbit point lights around the sphere row with zero heap allocations.
    for (const SPointLightOrbit &rOrbit : m_vctPointLights)
    {
      if (scene::Transform *pTr = m_oRegistry.TryGet<scene::Transform>(rOrbit.m_hEntity))
      {
        const float fAngle = rOrbit.m_fPhaseOffset + m_fElapsedSeconds * rOrbit.m_fAngularSpeed;
        const float fX = std::cos(fAngle) * rOrbit.m_fOrbitRadiusX;
        const float fY = rOrbit.m_fHeightBase + std::sin(fAngle * 1.5f) * rOrbit.m_fHeightAmp;
        const float fZ = std::sin(fAngle) * rOrbit.m_fOrbitRadiusZ;
        scene::CTransformHierarchy::SetLocalPosition(*pTr, core::math::Vec3(fX, fY, fZ));
      }
    }

    m_oTransformHierarchy.UpdateWorldTransforms(m_oRegistry);

    SLightSyncConfig oSyncConfig{};
    oSyncConfig.m_v3AmbientColor = core::math::Vec3(0.14f, 0.17f, 0.24f);
    oSyncConfig.m_fAmbientIntensity = 0.10f;
    m_oLastLightSyncStats = CLightSyncSystem::SyncFromRegistry(m_oRegistry, m_oLightScene, oSyncConfig);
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
    UpdateEcsLights();

    const int iWidth = oDevice.GetScreenWidth();
    const int iHeight = oDevice.GetScreenHeight();
    const float fAspect =
        (iWidth > 0 && iHeight > 0) ? (static_cast<float>(iWidth) / static_cast<float>(iHeight)) : 1.0f;
    const core::math::Mat4 m4ViewProj = m_oCamera.GetViewProjectionMatrix(fAspect);
    const core::math::Vec3 v3Eye = m_oCamera.GetEyePosition();

    SDirectionalShadowFrustumDesc oShadowFrustum{};
    oShadowFrustum.m_v3FocusCenter = core::math::Vec3(0.0f, -0.25f, 0.0f);
    oShadowFrustum.m_fHalfExtentX = 9.0f;
    oShadowFrustum.m_fHalfExtentY = 9.0f;
    oShadowFrustum.m_fBackDistance = 20.0f;
    oShadowFrustum.m_fForwardDistance = 20.0f;
    m_oShadowPass.BeginPass(m_oLightScene, oShadowFrustum);

    for (const SSphereEntry &rSphere : m_vctSpheres)
    {
      SShadowDrawItem oCaster{};
      oCaster.m_oVertices = {m_oSphereVertexBuffer, 0u, m_oSphereVertexBuffer.size};
      oCaster.m_oIndices = {m_oSphereIndexBuffer, 0u, m_oSphereIndexBuffer.size};
      oCaster.m_eIndexType = IndexType::U32;
      oCaster.m_uIndexCount = m_uSphereIndexCount;
      oCaster.m_m4WorldMatrix = core::math::Mat4::Translate(rSphere.m_v3Position);
      oCaster.m_bDoubleSided = rSphere.m_oMaterial.m_bDoubleSided;
      oCaster.m_bCastShadows = true;
      (void)m_oShadowPass.SubmitDraw(oCaster);
    }

    m_oPbrPass.BeginPass(m_oLightScene, m4ViewProj, v3Eye);
    m_oPbrPass.SetDirectionalShadowData(m_oShadowPass.GetGpuShadowData(), m_oShadowPass.GetShadowDepthTexture());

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
      oItem.m_oTextures = rSphere.m_oTextures;
      (void)m_oPbrPass.SubmitDraw(oItem);
    }

    {
      const std::uint32_t uPlaneMatIdx = m_oPbrPass.AddMaterial(m_oGroundPlane.m_oGpuMaterial);
      if (uPlaneMatIdx != kInvalidBindlessIndex)
      {
        SPbrDrawItem oPlaneItem{};
        oPlaneItem.m_oVertices = {m_oPlaneVertexBuffer, 0u, m_oPlaneVertexBuffer.size};
        oPlaneItem.m_oIndices = {m_oPlaneIndexBuffer, 0u, m_oPlaneIndexBuffer.size};
        oPlaneItem.m_eIndexType = IndexType::U32;
        oPlaneItem.m_uIndexCount = m_uPlaneIndexCount;
        oPlaneItem.m_m4WorldMatrix = core::math::Mat4::Translate(m_oGroundPlane.m_v3Position);
        oPlaneItem.m_uMaterialIndex = uPlaneMatIdx;
        oPlaneItem.m_eAlphaMode = m_oGroundPlane.m_oMaterial.m_eAlphaMode;
        oPlaneItem.m_bDoubleSided = false;
        oPlaneItem.m_oTextures = m_oGroundPlane.m_oTextures;
        (void)m_oPbrPass.SubmitDraw(oPlaneItem);
      }
    }

    m_oRenderGraph.Reset();
    const RGResourceHandle hBackbuffer =
        m_oRenderGraph.ImportBackbuffer("Backbuffer", EResourceState::Present, EResourceState::Present);
    const RGResourceHandle hDepth =
        m_oRenderGraph.ImportDepthTexture("MainDepth", {}, EResourceState::Undefined, EResourceState::Undefined);
    const RGResourceHandle hShadowMap = m_oShadowPass.AddToRenderGraph(m_oRenderGraph, "DirectionalShadowPass");

    m_oPbrPass.AddToRenderGraph(m_oRenderGraph, hBackbuffer, hDepth, ELoadOp::Clear, Color{16, 20, 28, 255},
                                ELoadOp::Clear, "PbrSpherePass", hShadowMap);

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
