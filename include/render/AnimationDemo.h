#pragma once

#include "assets/AnimationClip.h"
#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "assets/SkeletonAsset.h"
#include "core/jobs/JobSystem.h"
#include "core/math/Vec3.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "render/CubeOrbitDemo.h"
#include "render/LightSyncSystem.h"
#include "render/MaterialBindlessSystem.h"
#include "render/PbrPass.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "render/ShadowPass.h"
#include "render/SkinningSystem.h"
#include "scene/SceneHandles.h"
#include "scene/Transform.h"

#include <cstdint>
#include <string>
#include <vector>

namespace render
{
  class CImGuiPass;

  // F5-01 / F5-02 procedural skeletal animation & GPU skinning validation demo (--demo-animations).
  // Generates a 7-joint articulated humanoid skeleton, a smoothly weighted SkinnedMeshVertex mesh,
  // 3 procedural AnimationClips (Wave, Walk, Dance), PBR materials, and a ground plane entirely in
  // memory (no external .glb/.fbx files required), then evaluates poses in parallel via
  // CJobSystem + CSkinningSystem and renders animated characters with real-time directional shadows.
  class CAnimationDemo
  {
  public:
    struct SCharacterEntry
    {
      ecs::Entity m_hEntity = ecs::Entity::Invalid();
      SGpuMaterialData m_oGpuMaterial{};
      SMaterialTextureSet m_oTextures{};
      std::uint32_t m_uClipIndex = 0u;
    };

    bool Initialize(IRenderDevice &oDevice,
                    Backend eBackend,
                    std::string *pOutError = nullptr);

    void Shutdown(IRenderDevice &oDevice);

    // Evaluates skeletal poses, updates lights, and executes the RenderGraph for one frame.
    bool RenderFrame(IRenderDevice &oDevice, float fDeltaSeconds, CImGuiPass *pImGuiPass = nullptr);

    [[nodiscard]] bool IsInitialized() const noexcept
    {
      return m_bInitialized;
    }

    [[nodiscard]] COrbitCamera &GetCamera() noexcept
    {
      return m_oCamera;
    }

    [[nodiscard]] const COrbitCamera &GetCamera() const noexcept
    {
      return m_oCamera;
    }

    [[nodiscard]] const SSkinningEvalStats &GetLastSkinningStats() const noexcept
    {
      return m_oLastSkinningStats;
    }

  private:
    void HandleControls(IRenderDevice &oDevice);
    void UpdateLights() noexcept;

    bool m_bInitialized = false;
    bool m_bPaused = false;
    float m_fElapsedSeconds = 0.0f;
    std::uint32_t m_uSelectedClipMode = 0u; // 0 = mixed, 1..3 = force clip 0..2

    COrbitCamera m_oCamera{};
    ecs::CRegistry m_oRegistry{};
    scene::CTransformHierarchy m_oTransformHierarchy{};
    assets::CAssetManager m_oAssetManager{};
    core::jobs::CJobSystem m_oJobSystem{};
    CSkinningSystem m_oSkinningSystem{};

    CMaterialBindlessSystem m_oMaterialSystem{};
    CShadowDepthPass m_oShadowPass{};
    CPbrPass m_oPbrPass{};
    CRenderGraph m_oRenderGraph{};

    Buffer m_oSkinnedVertexBuffer{};
    Buffer m_oSkinnedIndexBuffer{};
    std::uint32_t m_uSkinnedIndexCount = 0u;

    Buffer m_oPlaneVertexBuffer{};
    Buffer m_oPlaneIndexBuffer{};
    std::uint32_t m_uPlaneIndexCount = 0u;

    SGpuMaterialData m_oGroundGpuMaterial{};
    SMaterialTextureSet m_oGroundTextures{};

    scene::SkeletonHandle m_hSkeleton = scene::SkeletonHandle::Invalid();
    std::vector<scene::AnimationClipHandle> m_vctClipHandles;
    std::vector<SCharacterEntry> m_vctCharacters;

    ecs::Entity m_hDirLight = ecs::Entity::Invalid();
    ecs::Entity m_hWarmPointLight = ecs::Entity::Invalid();
    ecs::Entity m_hCoolPointLight = ecs::Entity::Invalid();
    SGpuLightSceneData m_oLightScene{};
    SSkinningEvalStats m_oLastSkinningStats{};
  };

} // namespace render
