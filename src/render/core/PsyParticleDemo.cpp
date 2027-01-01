#include "render/PsyParticleDemo.h"

#include "assets/MaterialAsset.h"
#include "assets/MeshAsset.h"
#include "core/math/Quat.h"
#include "core/math/Vec2.h"
#include "core/math/Vec4.h"
#include "psy/PsyClock.h"
#include "psy/PsyDebugDraw.h"
#include "psy/PsyExpressionCompiler.h"
#include "psy/PsyLoader.h"
#include "render/ImGuiPass.h"
#include "scene/Light.h"
#include "scene/SceneComponents.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <thread>

namespace render
{
  namespace
  {
    void SetError(std::string *pOutError, const std::string &sMessage)
    {
      if (pOutError != nullptr)
        *pOutError = sMessage;
    }

    // Builds a 1x1x1 unit cube centered at the origin with outward normals and UVs.
    assets::MeshAsset BuildUnitBoxMesh()
    {
      assets::MeshAsset oMesh;

      struct SFaceDesc
      {
        core::math::Vec3 m_v3Normal;
        core::math::Vec3 m_av3Corners[4];
      };

      const SFaceDesc aFaces[6] = {
          // +Z front
          {core::math::Vec3(0.0f, 0.0f, 1.0f),
           {core::math::Vec3(-0.5f, -0.5f, 0.5f),
            core::math::Vec3(0.5f, -0.5f, 0.5f),
            core::math::Vec3(0.5f, 0.5f, 0.5f),
            core::math::Vec3(-0.5f, 0.5f, 0.5f)}},
          // -Z back
          {core::math::Vec3(0.0f, 0.0f, -1.0f),
           {core::math::Vec3(0.5f, -0.5f, -0.5f),
            core::math::Vec3(-0.5f, -0.5f, -0.5f),
            core::math::Vec3(-0.5f, 0.5f, -0.5f),
            core::math::Vec3(0.5f, 0.5f, -0.5f)}},
          // +X right
          {core::math::Vec3(1.0f, 0.0f, 0.0f),
           {core::math::Vec3(0.5f, -0.5f, 0.5f),
            core::math::Vec3(0.5f, -0.5f, -0.5f),
            core::math::Vec3(0.5f, 0.5f, -0.5f),
            core::math::Vec3(0.5f, 0.5f, 0.5f)}},
          // -X left
          {core::math::Vec3(-1.0f, 0.0f, 0.0f),
           {core::math::Vec3(-0.5f, -0.5f, -0.5f),
            core::math::Vec3(-0.5f, -0.5f, 0.5f),
            core::math::Vec3(-0.5f, 0.5f, 0.5f),
            core::math::Vec3(-0.5f, 0.5f, -0.5f)}},
          // +Y top
          {core::math::Vec3(0.0f, 1.0f, 0.0f),
           {core::math::Vec3(-0.5f, 0.5f, 0.5f),
            core::math::Vec3(0.5f, 0.5f, 0.5f),
            core::math::Vec3(0.5f, 0.5f, -0.5f),
            core::math::Vec3(-0.5f, 0.5f, -0.5f)}},
          // -Y bottom
          {core::math::Vec3(0.0f, -1.0f, 0.0f),
           {core::math::Vec3(-0.5f, -0.5f, -0.5f),
            core::math::Vec3(0.5f, -0.5f, -0.5f),
            core::math::Vec3(0.5f, -0.5f, 0.5f),
            core::math::Vec3(-0.5f, -0.5f, 0.5f)}},
      };

      const core::math::Vec2 aUvs[4] = {
          core::math::Vec2(0.0f, 0.0f),
          core::math::Vec2(1.0f, 0.0f),
          core::math::Vec2(1.0f, 1.0f),
          core::math::Vec2(0.0f, 1.0f),
      };

      for (const SFaceDesc &rFace : aFaces)
      {
        const std::uint32_t uBase = static_cast<std::uint32_t>(oMesh.m_vctVertices.size());
        for (std::uint32_t uCorner = 0u; uCorner < 4u; ++uCorner)
        {
          assets::MeshVertex oVtx{};
          oVtx.m_v3Position = rFace.m_av3Corners[uCorner];
          oVtx.m_v3Normal = rFace.m_v3Normal;
          oVtx.m_v2Uv = aUvs[uCorner];
          oMesh.m_vctVertices.push_back(oVtx);
        }

        oMesh.m_vctIndices.push_back(uBase + 0u);
        oMesh.m_vctIndices.push_back(uBase + 1u);
        oMesh.m_vctIndices.push_back(uBase + 2u);
        oMesh.m_vctIndices.push_back(uBase + 0u);
        oMesh.m_vctIndices.push_back(uBase + 2u);
        oMesh.m_vctIndices.push_back(uBase + 3u);
      }

      assets::MeshSubmesh oSubmesh{};
      oSubmesh.m_uFirstIndex = 0u;
      oSubmesh.m_uIndexCount = static_cast<std::uint32_t>(oMesh.m_vctIndices.size());
      oSubmesh.m_uBaseVertex = 0u;
      oSubmesh.m_uMaterialSlot = 0u;
      oMesh.m_vctSubmeshes.push_back(oSubmesh);
      oMesh.Finalize();
      return oMesh;
    }

    bool MakeProceduralPbrMaterial(IRenderDevice &oDevice,
                                   assets::CAssetManager &rAssetManager,
                                   CMaterialBindlessSystem &rMaterialSystem,
                                   const core::math::Vec4 &v4Albedo,
                                   float fMetallic,
                                   float fRoughness,
                                   SGpuMaterialData &rOutGpuMaterial,
                                   SMaterialTextureSet &rOutTextures,
                                   std::string *pOutError)
    {
      assets::MaterialAsset oMat;
      oMat.Reset();
      oMat.m_v4AlbedoFactor = v4Albedo;
      oMat.m_fMetallicFactor = fMetallic;
      oMat.m_fRoughnessFactor = fRoughness;
      return rMaterialSystem.ResolveMaterial(oDevice, rAssetManager, oMat, rOutGpuMaterial, pOutError, &rOutTextures);
    }

    core::math::Mat4 MakeBoxTransform(const core::math::Vec3 &v3Center, const core::math::Vec3 &v3Scale) noexcept
    {
      return core::math::Mat4::Translate(v3Center) * core::math::Mat4::Scale(v3Scale);
    }
  } // namespace

  bool CPsyParticleDemo::Initialize(IRenderDevice &oDevice,
                                    Backend eBackend,
                                    const char *pAssetsRoot,
                                    std::string *pOutError)
  {
    Shutdown(oDevice);
    if (pOutError != nullptr)
      pOutError->clear();

    scene::RegisterSceneComponents(m_oRegistry);
    editor::RegisterEditorComponents(m_oRegistry);
    psy::RegisterPsyComponents(m_oRegistry);

    const std::uint32_t uHwThreads = std::max(1u, std::min(4u, std::thread::hardware_concurrency()));
    if (!m_oJobSystem.Init(uHwThreads))
    {
      SetError(pOutError, "CPsyParticleDemo failed to initialize CJobSystem.");
      Shutdown(oDevice);
      return false;
    }

    m_oAssetManager.SetAssetRoot((pAssetsRoot != nullptr && pAssetsRoot[0] != '\0') ? pAssetsRoot : "assets");
    m_oAssetManager.SetJobSystem(&m_oJobSystem);

    // Register CPsyLoader with CompileExpressionHook so explosion_impact.psy expressions compile cleanly.
    auto pPsyLoader = std::make_unique<psy::CPsyLoader>(psy::MakeExpressionCompilerHook());
    if (!m_oAssetManager.RegisterLoader<psy::CParticleSystemAsset>(".psy", std::move(pPsyLoader)))
    {
      SetError(pOutError, "CPsyParticleDemo failed to register CPsyLoader.");
      Shutdown(oDevice);
      return false;
    }

    if (!m_oHotReloader.Initialize(&m_oAssetManager))
    {
      SetError(pOutError, "CPsyParticleDemo failed to initialize CPsyHotReloader.");
      Shutdown(oDevice);
      return false;
    }

    if (!m_oPsySystem.Initialize(64u, &m_oAssetManager, &m_oHotReloader))
    {
      SetError(pOutError, "CPsyParticleDemo failed to initialize CParticleSystemEcsSystem.");
      Shutdown(oDevice);
      return false;
    }

    if (!m_oMaterialSystem.Initialize(oDevice))
    {
      SetError(pOutError, "CPsyParticleDemo failed to initialize CMaterialBindlessSystem.");
      Shutdown(oDevice);
      return false;
    }

    if (!m_oPbrPass.Initialize(oDevice, eBackend, pOutError))
    {
      Shutdown(oDevice);
      return false;
    }

    psy::SPsyRenderPassConfig oPsyRenderConfig{};
    oPsyRenderConfig.m_bEnableSoftParticles = true;
    if (!m_oPsyRenderPass.Initialize(oDevice, eBackend, oPsyRenderConfig, pOutError))
    {
      Shutdown(oDevice);
      return false;
    }

    if (!m_oDebugLinePass.Initialize(oDevice, eBackend, kDefaultDebugLineMaxSegments, pOutError))
    {
      Shutdown(oDevice);
      return false;
    }

    // 1. Procedural Ground Plane GPU buffers.
    const assets::MeshAsset oPlaneMesh = GeneratePlaneMesh(24.0f, 24.0f, 1u, 1u);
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
      SetError(pOutError, "CPsyParticleDemo failed to create ground plane GPU buffers.");
      Shutdown(oDevice);
      return false;
    }
    m_uPlaneIndexCount = oPlaneMesh.IndexCount();

    // 2. Procedural Unit Box GPU buffers for reference pillars & crates (Soft Particles visibility).
    const assets::MeshAsset oBoxMesh = BuildUnitBoxMesh();
    BufferDesc oBoxVbDesc{};
    oBoxVbDesc.size = static_cast<std::uint32_t>(oBoxMesh.m_vctVertices.size() * sizeof(assets::MeshVertex));
    oBoxVbDesc.usage = BufferUsage::Vertex;
    oBoxVbDesc.ring = false;
    oBoxVbDesc.initialData = oBoxMesh.m_vctVertices.data();
    m_oBoxVertexBuffer = oDevice.CreateBuffer(oBoxVbDesc);

    BufferDesc oBoxIbDesc{};
    oBoxIbDesc.size = static_cast<std::uint32_t>(oBoxMesh.m_vctIndices.size() * sizeof(std::uint32_t));
    oBoxIbDesc.usage = BufferUsage::Index;
    oBoxIbDesc.ring = false;
    oBoxIbDesc.initialData = oBoxMesh.m_vctIndices.data();
    m_oBoxIndexBuffer = oDevice.CreateBuffer(oBoxIbDesc);

    if (!m_oBoxVertexBuffer || !m_oBoxIndexBuffer)
    {
      SetError(pOutError, "CPsyParticleDemo failed to create reference box GPU buffers.");
      Shutdown(oDevice);
      return false;
    }
    m_uBoxIndexCount = oBoxMesh.IndexCount();

    if (!MakeProceduralPbrMaterial(oDevice, m_oAssetManager, m_oMaterialSystem,
                                   core::math::Vec4(0.24f, 0.27f, 0.32f, 1.0f), 0.05f, 0.85f,
                                   m_oGroundGpuMaterial, m_oGroundTextures, pOutError) ||
        !MakeProceduralPbrMaterial(oDevice, m_oAssetManager, m_oMaterialSystem,
                                   core::math::Vec4(0.45f, 0.48f, 0.54f, 1.0f), 0.10f, 0.68f,
                                   m_oPillarGpuMaterial, m_oPillarTextures, pOutError) ||
        !MakeProceduralPbrMaterial(oDevice, m_oAssetManager, m_oMaterialSystem,
                                   core::math::Vec4(0.62f, 0.44f, 0.30f, 1.0f), 0.25f, 0.52f,
                                   m_oAccentGpuMaterial, m_oAccentTextures, pOutError))
    {
      Shutdown(oDevice);
      return false;
    }

    // Place reference geometry near the 3 effects so Soft Particles depth-fade and occlusion stand out.
    m_vctReferenceProps.clear();
    // Torch brazier pedestal + close backdrop wall/pillar for FireTorch soft particle depth-fade.
    m_vctReferenceProps.push_back(
        {MakeBoxTransform(core::math::Vec3(-3.2f, 0.25f, 0.0f), core::math::Vec3(0.65f, 0.50f, 0.65f)), true});
    m_vctReferenceProps.push_back(
        {MakeBoxTransform(core::math::Vec3(-3.2f, 1.35f, -0.55f), core::math::Vec3(1.25f, 2.70f, 0.35f)), false});
    // Flanking cover crates near ExplosionImpact.
    m_vctReferenceProps.push_back(
        {MakeBoxTransform(core::math::Vec3(-1.15f, 0.45f, -0.95f), core::math::Vec3(0.85f, 0.90f, 0.85f)), true});
    m_vctReferenceProps.push_back(
        {MakeBoxTransform(core::math::Vec3(1.15f, 0.45f, -0.95f), core::math::Vec3(0.85f, 0.90f, 0.85f)), false});
    // Arcane obelisk pillar behind SpellTrail.
    m_vctReferenceProps.push_back(
        {MakeBoxTransform(core::math::Vec3(3.2f, 1.40f, -0.85f), core::math::Vec3(0.70f, 2.80f, 0.70f)), false});

    // 3. Load the 3 validation .psy effects from assets/vfx/.
    struct SEffectSpec
    {
      const char *m_szName;
      const char *m_szPath;
      core::math::Vec3 m_v3Position;
    };

    constexpr SEffectSpec kEffectSpecs[] = {
        {"FireTorch", "vfx/fire_torch.psy", core::math::Vec3(-3.2f, 0.55f, 0.0f)},
        {"ExplosionImpact", "vfx/explosion_impact.psy", core::math::Vec3(0.0f, 1.00f, 0.0f)},
        {"SpellTrail", "vfx/spell_trail.psy", core::math::Vec3(3.2f, 1.15f, 0.0f)},
    };

    m_oTransformHierarchy.Reserve(16u, 8u);
    m_oParticleInspector.ClearDemoPresets();
    m_oParticleInspector.ClearBlackboardParams();

    for (const SEffectSpec &rSpec : kEffectSpecs)
    {
      const psy::ParticleSystemAssetHandle hAsset =
          m_oAssetManager.Load<psy::CParticleSystemAsset>(rSpec.m_szPath);
      if (!hAsset.IsValid())
      {
        SetError(pOutError, std::string("CPsyParticleDemo failed to load ") + rSpec.m_szPath);
        Shutdown(oDevice);
        return false;
      }

      (void)m_oHotReloader.Watch(hAsset);
      if (const psy::CParticleSystemAsset *pAsset = m_oAssetManager.Get(hAsset))
      {
        (void)m_oPsyRenderPass.PrewarmAsset(oDevice, *pAsset, &m_oAssetManager);
        m_oParticleInspector.DiscoverBlackboardParams(*pAsset);
      }

      const ecs::Entity hEntity = m_oRegistry.CreateEntity();
      editor::SEntityName &rName = m_oRegistry.Emplace<editor::SEntityName>(hEntity);
      rName.SetName(rSpec.m_szName);

      scene::Transform &rTransform = m_oRegistry.Emplace<scene::Transform>(hEntity);
      scene::CTransformHierarchy::SetLocalPosition(rTransform, rSpec.m_v3Position);

      psy::ParticleSystemComponent &rComp = m_oRegistry.Emplace<psy::ParticleSystemComponent>(hEntity);
      rComp.m_hAsset = hAsset;
      rComp.m_bPlayOnAwake = true;
      rComp.m_bAutoDestroy = false;
      rComp.m_bDebugDrawBounds = m_bDebugDrawEnabled;
      rComp.m_bDebugDrawEmitters = m_bDebugDrawEnabled;

      SEffectEntry oEntry{};
      oEntry.m_hEntity = hEntity;
      oEntry.m_hAsset = hAsset;
      oEntry.m_v3FocusPos = rSpec.m_v3Position + core::math::Vec3(0.0f, 0.45f, 0.0f);
      oEntry.m_sName = rSpec.m_szName;
      oEntry.m_sAssetPath = rSpec.m_szPath;
      m_vctEffects.push_back(oEntry);

      editor::SParticleDemoPreset oPreset{};
      oPreset.m_sLabel = rSpec.m_szName;
      oPreset.m_sAssetPath = rSpec.m_szPath;
      oPreset.m_hAsset = hAsset;
      m_oParticleInspector.AddDemoPreset(std::move(oPreset));
    }

    if (!m_vctEffects.empty())
    {
      m_uSelectedEffectIndex = 0u;
      m_oEditorState.SelectEntity(m_vctEffects[0].m_hEntity);
    }

    // 4. Scene lighting (1 directional key light + warm torch light + cool arcane light).
    m_hDirLight = m_oRegistry.CreateEntity();
    {
      scene::Transform &rT = m_oRegistry.Emplace<scene::Transform>(m_hDirLight);
      scene::CTransformHierarchy::SetLocalRotation(
          rT, core::math::Quat::FromEulerXYZ(core::math::Vec3(-0.70f, 0.50f, 0.0f)));
      m_oRegistry.Emplace<scene::Light>(
          m_hDirLight, scene::Light::MakeDirectional(core::math::Vec3(0.88f, 0.92f, 1.0f), 1.6f, false));
    }

    m_hFirePointLight = m_oRegistry.CreateEntity();
    {
      scene::Transform &rT = m_oRegistry.Emplace<scene::Transform>(m_hFirePointLight);
      scene::CTransformHierarchy::SetLocalPosition(rT, core::math::Vec3(-3.2f, 1.35f, 0.25f));
      m_oRegistry.Emplace<scene::Light>(
          m_hFirePointLight, scene::Light::MakePoint(core::math::Vec3(1.0f, 0.52f, 0.18f), 14.0f, 9.0f, false));
    }

    m_hSpellPointLight = m_oRegistry.CreateEntity();
    {
      scene::Transform &rT = m_oRegistry.Emplace<scene::Transform>(m_hSpellPointLight);
      scene::CTransformHierarchy::SetLocalPosition(rT, core::math::Vec3(3.2f, 1.45f, 0.25f));
      m_oRegistry.Emplace<scene::Light>(
          m_hSpellPointLight, scene::Light::MakePoint(core::math::Vec3(0.25f, 0.68f, 1.0f), 14.0f, 9.0f, false));
    }

    FocusOverviewCamera();
    m_oCamera.SetAutoOrbitEnabled(false);
    UpdateLights();

    m_oMetricsPanel.Reset();
    m_bInitialized = true;
    return true;
  }

  void CPsyParticleDemo::Shutdown(IRenderDevice &oDevice)
  {
    m_oRenderGraph.ReleaseTransientResources(oDevice);
    m_oRenderGraph.Reset();
    m_oDebugDraw.Clear();

    m_vctEffects.clear();
    m_vctReferenceProps.clear();
    m_hDirLight = ecs::Entity::Invalid();
    m_hFirePointLight = ecs::Entity::Invalid();
    m_hSpellPointLight = ecs::Entity::Invalid();

    if (m_oBoxIndexBuffer)
    {
      oDevice.DestroyBuffer(m_oBoxIndexBuffer);
      m_oBoxIndexBuffer = {};
    }
    if (m_oBoxVertexBuffer)
    {
      oDevice.DestroyBuffer(m_oBoxVertexBuffer);
      m_oBoxVertexBuffer = {};
    }
    if (m_oPlaneIndexBuffer)
    {
      oDevice.DestroyBuffer(m_oPlaneIndexBuffer);
      m_oPlaneIndexBuffer = {};
    }
    if (m_oPlaneVertexBuffer)
    {
      oDevice.DestroyBuffer(m_oPlaneVertexBuffer);
      m_oPlaneVertexBuffer = {};
    }

    m_uPlaneIndexCount = 0u;
    m_uBoxIndexCount = 0u;

    m_oDebugLinePass.Shutdown(oDevice);
    m_oPsyRenderPass.Shutdown(oDevice);
    m_oPbrPass.Shutdown(oDevice);
    m_oMaterialSystem.Shutdown(oDevice);
    m_oPsySystem.Shutdown();
    m_oHotReloader.Shutdown();
    m_oAssetManager.UnloadAll();
    m_oRegistry.Clear();
    m_oJobSystem.Shutdown();
    m_oEditorState.ClearSelection();
    m_oParticleInspector.ClearDemoPresets();
    m_oParticleInspector.ClearBlackboardParams();

    m_fElapsedSeconds = 0.0f;
    m_bPaused = false;
    m_bDebugDrawEnabled = false;
    m_uSelectedEffectIndex = 0u;
    m_bInitialized = false;
  }

  void CPsyParticleDemo::SelectEffect(std::uint32_t uEffectIndex, bool bFocusCamera) noexcept
  {
    if (uEffectIndex >= m_vctEffects.size())
      return;

    m_uSelectedEffectIndex = uEffectIndex;
    const SEffectEntry &rEntry = m_vctEffects[uEffectIndex];
    m_oEditorState.SelectEntity(rEntry.m_hEntity);

    if (bFocusCamera)
    {
      m_oCamera.SetTarget(rEntry.m_v3FocusPos);
      m_oCamera.SetDistance(4.4f);
    }
  }

  void CPsyParticleDemo::FocusOverviewCamera() noexcept
  {
    m_oCamera.SetTarget(core::math::Vec3(0.0f, 1.15f, 0.0f));
    m_oCamera.SetDistance(8.6f);
    m_oCamera.SetAngles(0.0f, 0.26f);
  }

  void CPsyParticleDemo::SetDebugDrawEnabled(bool bEnabled) noexcept
  {
    m_bDebugDrawEnabled = bEnabled;
    SyncEntityDebugFlags(bEnabled);
  }

  void CPsyParticleDemo::SyncEntityDebugFlags(bool bEnabled) noexcept
  {
    for (const SEffectEntry &rEntry : m_vctEffects)
    {
      if (psy::ParticleSystemComponent *pComp = m_oRegistry.TryGet<psy::ParticleSystemComponent>(rEntry.m_hEntity))
      {
        pComp->m_bDebugDrawBounds = bEnabled;
        pComp->m_bDebugDrawEmitters = bEnabled;
      }
    }
  }

  void CPsyParticleDemo::HandleDeviceControls(IRenderDevice &oDevice)
  {
    if (oDevice.IsKeyPressed(Key::P))
    {
      m_bPaused = !m_bPaused;
    }

    if (oDevice.IsKeyPressed(Key::R))
    {
      for (const SEffectEntry &rEntry : m_vctEffects)
        (void)m_oPsySystem.Restart(m_oRegistry, rEntry.m_hEntity, true);
    }

    if (!m_vctEffects.empty())
    {
      const std::uint32_t uCount = static_cast<std::uint32_t>(m_vctEffects.size());
      if (oDevice.IsKeyPressed(Key::Right))
        SelectEffect((m_uSelectedEffectIndex + 1u) % uCount, true);
      else if (oDevice.IsKeyPressed(Key::Left))
        SelectEffect((m_uSelectedEffectIndex + uCount - 1u) % uCount, true);
    }
  }

  void CPsyParticleDemo::HandleImGuiControls()
  {
    const ImGuiIO &rIo = ImGui::GetIO();
    if (rIo.WantCaptureKeyboard || rIo.WantTextInput)
      return;

    if (ImGui::IsKeyPressed(ImGuiKey_1, false))
      SelectEffect(0u, true);
    else if (ImGui::IsKeyPressed(ImGuiKey_2, false))
      SelectEffect(1u, true);
    else if (ImGui::IsKeyPressed(ImGuiKey_3, false))
      SelectEffect(2u, true);
    else if (ImGui::IsKeyPressed(ImGuiKey_0, false))
      FocusOverviewCamera();

    if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
    {
      const ecs::Entity hSelected = m_oEditorState.GetSelectedEntity();
      if (hSelected.IsValid() && m_oRegistry.Has<psy::ParticleSystemComponent>(hSelected))
      {
        (void)m_oPsySystem.Restart(m_oRegistry, hSelected, true);
      }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_B, false))
    {
      const ecs::Entity hSelected = m_oEditorState.GetSelectedEntity();
      if (hSelected.IsValid() && m_oRegistry.Has<psy::ParticleSystemComponent>(hSelected))
      {
        (void)m_oPsySystem.TriggerBurst(m_oRegistry, hSelected, 0u, 24u);
      }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_G, false))
    {
      SetDebugDrawEnabled(!m_bDebugDrawEnabled);
    }
  }

  void CPsyParticleDemo::DrawControlsOverlay()
  {
    ImGui::SetNextWindowPos(ImVec2(14.0f, 14.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(300.0f, 0.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("PSY Demo Controls"))
    {
      ImGui::TextUnformatted("Select & Focus Effect:");
      for (std::uint32_t uIdx = 0u; uIdx < m_vctEffects.size(); ++uIdx)
      {
        if (uIdx > 0u)
          ImGui::SameLine();
        const bool bSelected = (uIdx == m_uSelectedEffectIndex);
        if (bSelected)
          ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.52f, 0.85f, 1.0f));
        if (ImGui::Button(m_vctEffects[uIdx].m_sName.c_str()))
          SelectEffect(uIdx, true);
        if (bSelected)
          ImGui::PopStyleColor();
      }

      if (ImGui::Button("Overview (0)"))
        FocusOverviewCamera();
      ImGui::SameLine();
      if (ImGui::Button("Restart Selected (Space)"))
      {
        const ecs::Entity hSelected = m_oEditorState.GetSelectedEntity();
        if (hSelected.IsValid())
          (void)m_oPsySystem.Restart(m_oRegistry, hSelected, true);
      }

      if (ImGui::Button("Burst +24 (B)"))
      {
        const ecs::Entity hSelected = m_oEditorState.GetSelectedEntity();
        if (hSelected.IsValid())
          (void)m_oPsySystem.TriggerBurst(m_oRegistry, hSelected, 0u, 24u);
      }
      ImGui::SameLine();
      if (ImGui::Button("Restart All (R)"))
      {
        for (const SEffectEntry &rEntry : m_vctEffects)
          (void)m_oPsySystem.Restart(m_oRegistry, rEntry.m_hEntity, true);
      }

      bool bDebug = m_bDebugDrawEnabled;
      if (ImGui::Checkbox("Debug Draw Bounds & Emitters (G)", &bDebug))
        SetDebugDrawEnabled(bDebug);

      ImGui::Checkbox("Pause Simulation (P)", &m_bPaused);

      ImGui::Separator();
      ImGui::TextDisabled("Hotkeys: 1/2/3 Focus | 0 Overview | Space Restart");
      ImGui::TextDisabled("B Burst | G Debug Draw | P Pause | R Restart All");
    }
    ImGui::End();
  }

  void CPsyParticleDemo::UpdateLights() noexcept
  {
    if (scene::Light *pFireLight = m_oRegistry.TryGet<scene::Light>(m_hFirePointLight))
    {
      const float fFlicker =
          1.0f + 0.14f * std::sin(m_fElapsedSeconds * 11.0f) + 0.08f * std::cos(m_fElapsedSeconds * 17.3f);
      pFireLight->m_fIntensity = 14.0f * fFlicker;
    }

    if (scene::Transform *pSpellTr = m_oRegistry.TryGet<scene::Transform>(m_hSpellPointLight))
    {
      scene::CTransformHierarchy::SetLocalPosition(
          *pSpellTr,
          core::math::Vec3(3.2f + 0.55f * std::cos(m_fElapsedSeconds * 1.4f),
                           1.45f + 0.25f * std::sin(m_fElapsedSeconds * 2.1f),
                           0.55f * std::sin(m_fElapsedSeconds * 1.4f)));
    }

    m_oTransformHierarchy.UpdateWorldTransforms(m_oRegistry);

    SLightSyncConfig oSyncConfig{};
    oSyncConfig.m_v3AmbientColor = core::math::Vec3(0.14f, 0.17f, 0.24f);
    oSyncConfig.m_fAmbientIntensity = 0.18f;
    (void)CLightSyncSystem::SyncFromRegistry(m_oRegistry, m_oLightScene, oSyncConfig);
  }

  bool CPsyParticleDemo::RenderFrame(IRenderDevice &oDevice, float fDeltaSeconds, CImGuiPass *pImGuiPass)
  {
    if (!m_bInitialized)
      return false;

    const bool bUseImGui = (pImGuiPass != nullptr && pImGuiPass->IsInitialized());
    const bool bAllowMouseInput = !bUseImGui || !pImGuiPass->WantCaptureMouse();
    const bool bAllowKeyboardInput = !bUseImGui || !pImGuiPass->WantCaptureKeyboard();

    const float fSafeDelta = std::max(0.0f, fDeltaSeconds);

    m_oCamera.Update(fSafeDelta, oDevice, bAllowMouseInput, bAllowKeyboardInput);
    if (bAllowKeyboardInput)
      HandleDeviceControls(oDevice);

    // 1. Poll .psy files for live hot-reload edits on disk.
    (void)m_oHotReloader.Poll(fSafeDelta);

    if (!m_bPaused)
      m_fElapsedSeconds += fSafeDelta;

    // 2. Update scene transforms & lighting.
    UpdateLights();

    // 3. Advance ECS particle simulation across all active ParticleSystemComponent entities.
    const float fSimDelta = m_bPaused ? 0.0f : fSafeDelta;
    m_oPsySystem.Tick(m_oRegistry, psy::SPsyFrameTime::Uniform(fSimDelta), nullptr, nullptr, &m_oJobSystem);

    const int iWidth = std::max(1, oDevice.GetScreenWidth());
    const int iHeight = std::max(1, oDevice.GetScreenHeight());
    const float fAspect = static_cast<float>(iWidth) / static_cast<float>(iHeight);

    const core::math::Mat4 m4View = m_oCamera.GetViewMatrix();
    const core::math::Mat4 m4Proj = m_oCamera.GetProjectionMatrix(fAspect);
    const core::math::Mat4 m4ViewProj = m4Proj * m4View;
    const core::math::Vec3 v3Eye = m_oCamera.GetEyePosition();

    // 4. Submit reference PBR geometry (ground plane + pillars/crates).
    m_oPbrPass.BeginPass(m_oLightScene, m4ViewProj, v3Eye);

    const std::uint32_t uGroundMatIdx = m_oPbrPass.AddMaterial(m_oGroundGpuMaterial);
    if (uGroundMatIdx != kInvalidBindlessIndex)
    {
      SPbrDrawItem oPlaneItem{};
      oPlaneItem.m_oVertices = {m_oPlaneVertexBuffer, 0u, m_oPlaneVertexBuffer.size};
      oPlaneItem.m_oIndices = {m_oPlaneIndexBuffer, 0u, m_oPlaneIndexBuffer.size};
      oPlaneItem.m_eIndexType = IndexType::U32;
      oPlaneItem.m_uIndexCount = m_uPlaneIndexCount;
      oPlaneItem.m_m4WorldMatrix = core::math::Mat4::Identity();
      oPlaneItem.m_uMaterialIndex = uGroundMatIdx;
      oPlaneItem.m_bDoubleSided = false;
      oPlaneItem.m_oTextures = m_oGroundTextures;
      (void)m_oPbrPass.SubmitDraw(oPlaneItem);
    }

    const std::uint32_t uPillarMatIdx = m_oPbrPass.AddMaterial(m_oPillarGpuMaterial);
    const std::uint32_t uAccentMatIdx = m_oPbrPass.AddMaterial(m_oAccentGpuMaterial);
    if (uPillarMatIdx != kInvalidBindlessIndex && uAccentMatIdx != kInvalidBindlessIndex)
    {
      for (const SReferenceProp &rProp : m_vctReferenceProps)
      {
        SPbrDrawItem oPropItem{};
        oPropItem.m_oVertices = {m_oBoxVertexBuffer, 0u, m_oBoxVertexBuffer.size};
        oPropItem.m_oIndices = {m_oBoxIndexBuffer, 0u, m_oBoxIndexBuffer.size};
        oPropItem.m_eIndexType = IndexType::U32;
        oPropItem.m_uIndexCount = m_uBoxIndexCount;
        oPropItem.m_m4WorldMatrix = rProp.m_m4WorldMatrix;
        oPropItem.m_uMaterialIndex = rProp.m_bUseAccentMaterial ? uAccentMatIdx : uPillarMatIdx;
        oPropItem.m_bDoubleSided = false;
        oPropItem.m_oTextures = rProp.m_bUseAccentMaterial ? m_oAccentTextures : m_oPillarTextures;
        (void)m_oPbrPass.SubmitDraw(oPropItem);
      }
    }

    // 5. Submit all active PSY particle system instances.
    const psy::SPsyCameraViewDesc oPsyCamera = psy::SPsyCameraViewDesc::FromViewAndProj(m4View, m4Proj, v3Eye);
    m_oPsyRenderPass.BeginPass(oPsyCamera);
    m_oPsyRenderPass.SetLightScene(m_oLightScene);

    for (const SEffectEntry &rEntry : m_vctEffects)
    {
      if (const psy::CParticleSystemInstance *pInst = m_oPsySystem.TryGetInstance(m_oRegistry, rEntry.m_hEntity))
      {
        (void)m_oPsyRenderPass.SubmitInstance(oDevice, *pInst, &m_oAssetManager);
      }
    }

    // 6. Optional PSY debug draw (bounds + emitter shapes).
    m_oDebugDraw.Clear();
    bool bAnyEntityDebug = m_bDebugDrawEnabled;
    if (!bAnyEntityDebug)
    {
      for (const SEffectEntry &rEntry : m_vctEffects)
      {
        if (const psy::ParticleSystemComponent *pComp =
                m_oRegistry.TryGet<psy::ParticleSystemComponent>(rEntry.m_hEntity))
        {
          if (pComp->m_bDebugDrawBounds || pComp->m_bDebugDrawEmitters)
          {
            bAnyEntityDebug = true;
            break;
          }
        }
      }
    }
    if (bAnyEntityDebug)
    {
      psy::DrawParticleSystemsDebug(m_oDebugDraw, m_oRegistry, m_oPsySystem);
    }
    m_oDebugLinePass.SetViewProjection(m4ViewProj);

    // 7. Build, compile, and execute CRenderGraph (Vulkan & Metal compatible).
    m_oRenderGraph.Reset();
    const RGResourceHandle hBackbuffer =
        m_oRenderGraph.ImportBackbuffer("Backbuffer", EResourceState::Present, EResourceState::Present);
    const RGResourceHandle hDepth =
        m_oRenderGraph.ImportDepthTexture("MainDepth", {}, EResourceState::Undefined, EResourceState::Undefined);

    // Store PBR scene depth (EStoreOp::Store) so PsyOpaquePass, Metal PsyDepthCopyPass, and
    // Vulkan/Metal PsyTransparentPass Soft Particles sample the exact floor & pillar depth.
    m_oPbrPass.AddToRenderGraph(m_oRenderGraph,
                                hBackbuffer,
                                hDepth,
                                ELoadOp::Clear,
                                Color{14, 17, 24, 255},
                                ELoadOp::Clear,
                                "PbrReferencePass",
                                {},
                                EStoreOp::Store);

    (void)m_oPsyRenderPass.AddPassesToRenderGraph(m_oRenderGraph,
                                                  oDevice,
                                                  hBackbuffer,
                                                  hDepth,
                                                  iWidth,
                                                  iHeight,
                                                  ELoadOp::Load,
                                                  Color{14, 17, 24, 255},
                                                  ELoadOp::Load);

    if (!m_oDebugDraw.IsEmpty())
    {
      (void)m_oDebugLinePass.AddToRenderGraph(m_oRenderGraph,
                                              hBackbuffer,
                                              hDepth,
                                              m_oDebugDraw,
                                              "PsyDebugLinesPass",
                                              EStoreOp::DontCare);
    }

    if (bUseImGui)
    {
      if (pImGuiPass->BeginFrame(oDevice, fSafeDelta))
      {
        HandleImGuiControls();
        DrawControlsOverlay();

        m_oParticleInspector.Draw(m_oRegistry,
                                  m_oEditorState,
                                  m_oPsySystem,
                                  &m_oHotReloader,
                                  nullptr,
                                  &m_oJobSystem,
                                  "Particle Inspector");

        editor::SMetricsCollectorSources oMetricsSources{};
        oMetricsSources.m_pRenderGraph = &m_oRenderGraph;
        oMetricsSources.m_pPbrPass = &m_oPbrPass;
        oMetricsSources.m_pJobSystem = &m_oJobSystem;
        oMetricsSources.m_pDevice = &oDevice;
        oMetricsSources.m_pPsySystem = &m_oPsySystem;
        oMetricsSources.m_pPsyRenderPass = &m_oPsyRenderPass;
        oMetricsSources.m_fDeltaSeconds = fSafeDelta;
        m_oMetricsPanel.CollectAndRecord(oMetricsSources);
        m_oMetricsPanel.Draw("Metrics");

        pImGuiPass->AddToRenderGraph(m_oRenderGraph, hBackbuffer, "ImGuiPass");
      }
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
