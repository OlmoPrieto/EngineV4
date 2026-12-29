#include "render/AnimationDemo.h"

#include "assets/MeshAsset.h"
#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "render/ImGuiPass.h"
#include "scene/Light.h"
#include "scene/SceneComponents.h"
#include "scene/SkinnedMeshRenderer.h"
#include "scene/Transform.h"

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
      if (pOutError)
        *pOutError = sMessage;
    }

    template <typename TAsset>
    class CMemoryAssetLoader final : public assets::IAssetLoader<TAsset>
    {
    public:
      explicit CMemoryAssetLoader(TAsset oAsset)
          : m_oAsset(std::move(oAsset))
      {
      }

      bool Load(const assets::AssetLoadContext &, TAsset &rOutAsset) override
      {
        rOutAsset = m_oAsset;
        return true;
      }

    private:
      TAsset m_oAsset;
    };

    // Builds a 7-joint hierarchical humanoid skeleton in Right-Handed Y-Up space (feet at y = 0).
    assets::SkeletonAsset BuildProceduralHumanoidSkeleton()
    {
      assets::SkeletonAsset oSkel;
      oSkel.m_sName = "ProceduralHumanoid";

      struct SJointDef
      {
        const char *m_szName;
        int32_t m_iParent;
        core::math::Vec3 m_v3LocalPos;
      };

      constexpr SJointDef kJoints[] = {
          {"Root", assets::kInvalidJointIndex, core::math::Vec3(0.0f, 0.90f, 0.0f)},
          {"Spine", 0, core::math::Vec3(0.0f, 0.25f, 0.0f)},
          {"Head", 1, core::math::Vec3(0.0f, 0.52f, 0.0f)},
          {"LeftArm", 1, core::math::Vec3(-0.34f, 0.34f, 0.0f)},
          {"RightArm", 1, core::math::Vec3(0.34f, 0.34f, 0.0f)},
          {"LeftLeg", 0, core::math::Vec3(-0.14f, -0.05f, 0.0f)},
          {"RightLeg", 0, core::math::Vec3(0.14f, -0.05f, 0.0f)},
      };

      const uint32_t uCount = static_cast<uint32_t>(sizeof(kJoints) / sizeof(kJoints[0]));
      oSkel.Reserve(uCount);

      std::vector<core::math::Vec3> vctModelPositions(uCount, core::math::Vec3::Zero());
      for (uint32_t i = 0u; i < uCount; ++i)
      {
        oSkel.m_vctJointNames.emplace_back(kJoints[i].m_szName);
        oSkel.m_vctParentIndices.push_back(kJoints[i].m_iParent);

        assets::JointTransform oLocalPose = assets::JointTransform::Identity();
        oLocalPose.m_v3Translation = kJoints[i].m_v3LocalPos;
        oSkel.m_vctBindLocalPoses.push_back(oLocalPose);

        const core::math::Vec3 v3ParentPos =
            (kJoints[i].m_iParent >= 0) ? vctModelPositions[static_cast<uint32_t>(kJoints[i].m_iParent)]
                                        : core::math::Vec3::Zero();
        vctModelPositions[i] = v3ParentPos + kJoints[i].m_v3LocalPos;
        oSkel.m_vctInverseBindMatrices.push_back(core::math::Mat4::Translate(-vctModelPositions[i]));
      }

      (void)oSkel.Finalize();
      return oSkel;
    }

    // Appends a vertically subdivided box with smooth 2-bone linear blend skinning along Y.
    void AppendSkinnedBox(assets::MeshAsset &rMesh,
                          const core::math::Vec3 &v3Center,
                          const core::math::Vec3 &v3HalfExtents,
                          uint32_t uVerticalSegments,
                          uint16_t uBottomJoint,
                          uint16_t uTopJoint,
                          float fBlendStartT = 0.0f,
                          float fBlendEndT = 1.0f)
    {
      const uint32_t uSegs = std::max(1u, uVerticalSegments);
      const float fMinY = v3Center.m_fY - v3HalfExtents.m_fY;
      const float fMaxY = v3Center.m_fY + v3HalfExtents.m_fY;

      auto PushVertex = [&](const core::math::Vec3 &v3Pos,
                            const core::math::Vec3 &v3Normal,
                            float fU,
                            float fV,
                            float fHeightT)
      {
        assets::MeshVertex oVtx{};
        oVtx.m_v3Position = v3Pos;
        oVtx.m_v3Normal = v3Normal;
        oVtx.m_v2Uv = core::math::Vec2(fU, fV);
        rMesh.m_vctVertices.push_back(oVtx);

        float fTopWeight = 0.0f;
        if (uBottomJoint == uTopJoint)
        {
          fTopWeight = 0.0f;
        }
        else if (fBlendEndT > fBlendStartT)
        {
          const float fT = std::clamp((fHeightT - fBlendStartT) / (fBlendEndT - fBlendStartT), 0.0f, 1.0f);
          fTopWeight = fT;
        }
        else
        {
          fTopWeight = (fHeightT >= 0.5f) ? 1.0f : 0.0f;
        }

        assets::MeshSkinData oSkin{};
        oSkin.m_auJoints[0] = uBottomJoint;
        oSkin.m_auJoints[1] = uTopJoint;
        oSkin.m_v4Weights = core::math::Vec4(1.0f - fTopWeight, fTopWeight, 0.0f, 0.0f);
        oSkin.NormalizeWeights();
        rMesh.m_vctSkinData.push_back(oSkin);
      };

      // 4 side faces subdivided vertically so skinning bends smoothly.
      struct SSideFace
      {
        core::math::Vec3 m_v3Normal;
        core::math::Vec3 m_v3Right;
      };

      const SSideFace aSides[4] = {
          {core::math::Vec3(0.0f, 0.0f, 1.0f), core::math::Vec3(1.0f, 0.0f, 0.0f)},
          {core::math::Vec3(1.0f, 0.0f, 0.0f), core::math::Vec3(0.0f, 0.0f, -1.0f)},
          {core::math::Vec3(0.0f, 0.0f, -1.0f), core::math::Vec3(-1.0f, 0.0f, 0.0f)},
          {core::math::Vec3(-1.0f, 0.0f, 0.0f), core::math::Vec3(0.0f, 0.0f, 1.0f)},
      };

      for (const SSideFace &rSide : aSides)
      {
        const uint32_t uBaseVertex = static_cast<uint32_t>(rMesh.m_vctVertices.size());
        const float fHalfRight =
            std::fabs(rSide.m_v3Right.m_fX) * v3HalfExtents.m_fX +
            std::fabs(rSide.m_v3Right.m_fZ) * v3HalfExtents.m_fZ;
        const float fHalfForward =
            std::fabs(rSide.m_v3Normal.m_fX) * v3HalfExtents.m_fX +
            std::fabs(rSide.m_v3Normal.m_fZ) * v3HalfExtents.m_fZ;

        for (uint32_t iSeg = 0u; iSeg <= uSegs; ++iSeg)
        {
          const float fT = static_cast<float>(iSeg) / static_cast<float>(uSegs);
          const float fY = fMinY + (fMaxY - fMinY) * fT;
          const core::math::Vec3 v3RowCenter(v3Center.m_fX, fY, v3Center.m_fZ);
          const core::math::Vec3 v3Left =
              v3RowCenter + rSide.m_v3Normal * fHalfForward - rSide.m_v3Right * fHalfRight;
          const core::math::Vec3 v3Right =
              v3RowCenter + rSide.m_v3Normal * fHalfForward + rSide.m_v3Right * fHalfRight;

          PushVertex(v3Left, rSide.m_v3Normal, 0.0f, fT, fT);
          PushVertex(v3Right, rSide.m_v3Normal, 1.0f, fT, fT);
        }

        for (uint32_t iSeg = 0u; iSeg < uSegs; ++iSeg)
        {
          const uint32_t uBl = uBaseVertex + iSeg * 2u;
          const uint32_t uBr = uBl + 1u;
          const uint32_t uTl = uBl + 2u;
          const uint32_t uTr = uBl + 3u;
          rMesh.m_vctIndices.push_back(uBl);
          rMesh.m_vctIndices.push_back(uBr);
          rMesh.m_vctIndices.push_back(uTr);
          rMesh.m_vctIndices.push_back(uBl);
          rMesh.m_vctIndices.push_back(uTr);
          rMesh.m_vctIndices.push_back(uTl);
        }
      }

      // Top and bottom caps (CCW outward).
      auto AppendCap = [&](float fY, const core::math::Vec3 &v3Normal, float fHeightT, bool bTop)
      {
        const uint32_t uBase = static_cast<uint32_t>(rMesh.m_vctVertices.size());
        const core::math::Vec3 v3P0(v3Center.m_fX - v3HalfExtents.m_fX, fY, v3Center.m_fZ - v3HalfExtents.m_fZ);
        const core::math::Vec3 v3P1(v3Center.m_fX + v3HalfExtents.m_fX, fY, v3Center.m_fZ - v3HalfExtents.m_fZ);
        const core::math::Vec3 v3P2(v3Center.m_fX + v3HalfExtents.m_fX, fY, v3Center.m_fZ + v3HalfExtents.m_fZ);
        const core::math::Vec3 v3P3(v3Center.m_fX - v3HalfExtents.m_fX, fY, v3Center.m_fZ + v3HalfExtents.m_fZ);

        PushVertex(v3P0, v3Normal, 0.0f, 0.0f, fHeightT);
        PushVertex(v3P1, v3Normal, 1.0f, 0.0f, fHeightT);
        PushVertex(v3P2, v3Normal, 1.0f, 1.0f, fHeightT);
        PushVertex(v3P3, v3Normal, 0.0f, 1.0f, fHeightT);

        if (bTop)
        {
          rMesh.m_vctIndices.push_back(uBase + 0u);
          rMesh.m_vctIndices.push_back(uBase + 3u);
          rMesh.m_vctIndices.push_back(uBase + 2u);
          rMesh.m_vctIndices.push_back(uBase + 0u);
          rMesh.m_vctIndices.push_back(uBase + 2u);
          rMesh.m_vctIndices.push_back(uBase + 1u);
        }
        else
        {
          rMesh.m_vctIndices.push_back(uBase + 0u);
          rMesh.m_vctIndices.push_back(uBase + 1u);
          rMesh.m_vctIndices.push_back(uBase + 2u);
          rMesh.m_vctIndices.push_back(uBase + 0u);
          rMesh.m_vctIndices.push_back(uBase + 2u);
          rMesh.m_vctIndices.push_back(uBase + 3u);
        }
      };

      AppendCap(fMaxY, core::math::Vec3(0.0f, 1.0f, 0.0f), 1.0f, true);
      AppendCap(fMinY, core::math::Vec3(0.0f, -1.0f, 0.0f), 0.0f, false);
    }

    assets::MeshAsset BuildProceduralSkinnedHumanoidMesh()
    {
      assets::MeshAsset oMesh;

      // Joint indices: 0=Root, 1=Spine, 2=Head, 3=LeftArm, 4=RightArm, 5=LeftLeg, 6=RightLeg
      // Pelvis (Root)
      AppendSkinnedBox(oMesh, core::math::Vec3(0.0f, 0.90f, 0.0f), core::math::Vec3(0.20f, 0.11f, 0.12f), 2u, 0u, 0u);
      // Torso (smoothly blends Root -> Spine along Y)
      AppendSkinnedBox(oMesh, core::math::Vec3(0.0f, 1.28f, 0.0f), core::math::Vec3(0.22f, 0.27f, 0.13f), 6u, 0u, 1u,
                       0.0f, 0.65f);
      // Head (Head)
      AppendSkinnedBox(oMesh, core::math::Vec3(0.0f, 1.74f, 0.0f), core::math::Vec3(0.14f, 0.15f, 0.14f), 2u, 2u, 2u);
      // Left Arm (top blends slightly with Spine)
      AppendSkinnedBox(oMesh, core::math::Vec3(-0.34f, 1.18f, 0.0f), core::math::Vec3(0.075f, 0.30f, 0.075f), 4u, 3u,
                       1u, 0.80f, 1.0f);
      // Right Arm (top blends slightly with Spine)
      AppendSkinnedBox(oMesh, core::math::Vec3(0.34f, 1.18f, 0.0f), core::math::Vec3(0.075f, 0.30f, 0.075f), 4u, 4u, 1u,
                       0.80f, 1.0f);
      // Left Leg (top blends slightly with Root, bottom at y = 0.00)
      AppendSkinnedBox(oMesh, core::math::Vec3(-0.14f, 0.425f, 0.0f), core::math::Vec3(0.085f, 0.425f, 0.085f), 4u, 5u,
                       0u, 0.85f, 1.0f);
      // Right Leg (top blends slightly with Root, bottom at y = 0.00)
      AppendSkinnedBox(oMesh, core::math::Vec3(0.14f, 0.425f, 0.0f), core::math::Vec3(0.085f, 0.425f, 0.085f), 4u, 6u,
                       0u, 0.85f, 1.0f);

      assets::MeshSubmesh oSubmesh{};
      oSubmesh.m_uFirstIndex = 0u;
      oSubmesh.m_uIndexCount = static_cast<uint32_t>(oMesh.m_vctIndices.size());
      oSubmesh.m_uBaseVertex = 0u;
      oSubmesh.m_uMaterialSlot = 0u;
      oMesh.m_vctSubmeshes.push_back(oSubmesh);

      oMesh.Finalize();
      return oMesh;
    }

    void AddRotationKey(assets::AnimationChannel &rChannel,
                        float fTime,
                        const core::math::Vec3 &v3EulerRad)
    {
      rChannel.m_oRotation.m_vctTimes.push_back(fTime);
      rChannel.m_oRotation.m_vctValues.push_back(core::math::Quat::FromEulerXYZ(v3EulerRad));
    }

    void AddTranslationKey(assets::AnimationChannel &rChannel,
                           float fTime,
                           const core::math::Vec3 &v3Pos)
    {
      rChannel.m_oTranslation.m_vctTimes.push_back(fTime);
      rChannel.m_oTranslation.m_vctValues.push_back(v3Pos);
    }

    // Clip 0: Friendly Wave (2.0s loop)
    assets::AnimationClip BuildWaveClip(const assets::SkeletonAsset &rSkeleton)
    {
      assets::AnimationClip oClip;
      oClip.m_sName = "Wave";
      constexpr uint32_t kSamples = 17u;
      constexpr float kDuration = 2.0f;

      assets::AnimationChannel oRoot;
      oRoot.m_sJointName = "Root";
      assets::AnimationChannel oSpine;
      oSpine.m_sJointName = "Spine";
      assets::AnimationChannel oHead;
      oHead.m_sJointName = "Head";
      assets::AnimationChannel oLeftArm;
      oLeftArm.m_sJointName = "LeftArm";
      assets::AnimationChannel oRightArm;
      oRightArm.m_sJointName = "RightArm";

      for (uint32_t i = 0u; i < kSamples; ++i)
      {
        const float fT = kDuration * (static_cast<float>(i) / static_cast<float>(kSamples - 1u));
        const float fPhase = core::math::kTwoPi * (fT / kDuration);

        AddTranslationKey(oRoot, fT, core::math::Vec3(0.0f, 0.90f + 0.03f * std::sin(fPhase * 2.0f), 0.0f));
        AddRotationKey(oSpine, fT, core::math::Vec3(0.0f, 0.10f * std::sin(fPhase), 0.08f * std::sin(fPhase)));
        AddRotationKey(oHead, fT, core::math::Vec3(0.08f * std::sin(fPhase * 2.0f), 0.12f * std::cos(fPhase), 0.0f));
        AddRotationKey(oLeftArm, fT, core::math::Vec3(0.10f * std::sin(fPhase), 0.0f, -0.15f));
        AddRotationKey(oRightArm, fT, core::math::Vec3(0.0f, 0.0f, 2.35f + 0.45f * std::sin(fPhase * 2.0f)));
      }

      oClip.m_vctChannels = {oRoot, oSpine, oHead, oLeftArm, oRightArm};
      oClip.RecalculateDuration();
      (void)oClip.BindToSkeleton(rSkeleton);
      return oClip;
    }

    // Clip 1: Walk / March (1.6s loop)
    assets::AnimationClip BuildWalkClip(const assets::SkeletonAsset &rSkeleton)
    {
      assets::AnimationClip oClip;
      oClip.m_sName = "Walk";
      constexpr uint32_t kSamples = 17u;
      constexpr float kDuration = 1.6f;

      assets::AnimationChannel oRoot;
      oRoot.m_sJointName = "Root";
      assets::AnimationChannel oSpine;
      oSpine.m_sJointName = "Spine";
      assets::AnimationChannel oHead;
      oHead.m_sJointName = "Head";
      assets::AnimationChannel oLeftArm;
      oLeftArm.m_sJointName = "LeftArm";
      assets::AnimationChannel oRightArm;
      oRightArm.m_sJointName = "RightArm";
      assets::AnimationChannel oLeftLeg;
      oLeftLeg.m_sJointName = "LeftLeg";
      assets::AnimationChannel oRightLeg;
      oRightLeg.m_sJointName = "RightLeg";

      for (uint32_t i = 0u; i < kSamples; ++i)
      {
        const float fT = kDuration * (static_cast<float>(i) / static_cast<float>(kSamples - 1u));
        const float fPhase = core::math::kTwoPi * (fT / kDuration);
        const float fSwing = std::sin(fPhase);

        AddTranslationKey(oRoot, fT, core::math::Vec3(0.0f, 0.90f + 0.045f * std::fabs(std::cos(fPhase)), 0.0f));
        AddRotationKey(oRoot, fT, core::math::Vec3(0.0f, 0.12f * fSwing, 0.0f));
        AddRotationKey(oSpine, fT, core::math::Vec3(0.08f, -0.18f * fSwing, 0.0f));
        AddRotationKey(oHead, fT, core::math::Vec3(-0.05f, 0.06f * fSwing, 0.0f));
        AddRotationKey(oLeftLeg, fT, core::math::Vec3(0.58f * fSwing, 0.0f, 0.0f));
        AddRotationKey(oRightLeg, fT, core::math::Vec3(-0.58f * fSwing, 0.0f, 0.0f));
        AddRotationKey(oLeftArm, fT, core::math::Vec3(-0.48f * fSwing, 0.0f, -0.10f));
        AddRotationKey(oRightArm, fT, core::math::Vec3(0.48f * fSwing, 0.0f, 0.10f));
      }

      oClip.m_vctChannels = {oRoot, oSpine, oHead, oLeftArm, oRightArm, oLeftLeg, oRightLeg};
      oClip.RecalculateDuration();
      (void)oClip.BindToSkeleton(rSkeleton);
      return oClip;
    }

    // Clip 2: Energetic Dance / Spin (2.4s loop)
    assets::AnimationClip BuildDanceClip(const assets::SkeletonAsset &rSkeleton)
    {
      assets::AnimationClip oClip;
      oClip.m_sName = "Dance";
      constexpr uint32_t kSamples = 25u;
      constexpr float kDuration = 2.4f;

      assets::AnimationChannel oRoot;
      oRoot.m_sJointName = "Root";
      assets::AnimationChannel oSpine;
      oSpine.m_sJointName = "Spine";
      assets::AnimationChannel oHead;
      oHead.m_sJointName = "Head";
      assets::AnimationChannel oLeftArm;
      oLeftArm.m_sJointName = "LeftArm";
      assets::AnimationChannel oRightArm;
      oRightArm.m_sJointName = "RightArm";
      assets::AnimationChannel oLeftLeg;
      oLeftLeg.m_sJointName = "LeftLeg";
      assets::AnimationChannel oRightLeg;
      oRightLeg.m_sJointName = "RightLeg";

      for (uint32_t i = 0u; i < kSamples; ++i)
      {
        const float fT = kDuration * (static_cast<float>(i) / static_cast<float>(kSamples - 1u));
        const float fPhase = core::math::kTwoPi * (fT / kDuration);

        AddTranslationKey(oRoot, fT, core::math::Vec3(0.0f, 0.90f - 0.10f * (0.5f - 0.5f * std::cos(fPhase * 2.0f)), 0.0f));
        AddRotationKey(oRoot, fT, core::math::Vec3(0.0f, fPhase, 0.0f));
        AddRotationKey(oSpine, fT, core::math::Vec3(0.12f * std::sin(fPhase * 2.0f), 0.0f, 0.22f * std::sin(fPhase)));
        AddRotationKey(oHead, fT, core::math::Vec3(0.15f * std::sin(fPhase * 4.0f), 0.0f, 0.0f));
        AddRotationKey(oLeftArm, fT, core::math::Vec3(0.35f * std::sin(fPhase * 2.0f), 0.0f, -2.05f + 0.35f * std::cos(fPhase * 2.0f)));
        AddRotationKey(oRightArm, fT, core::math::Vec3(-0.35f * std::sin(fPhase * 2.0f), 0.0f, 2.05f - 0.35f * std::cos(fPhase * 2.0f)));
        AddRotationKey(oLeftLeg, fT, core::math::Vec3(-0.22f * (0.5f - 0.5f * std::cos(fPhase * 2.0f)), 0.0f, -0.10f));
        AddRotationKey(oRightLeg, fT, core::math::Vec3(-0.22f * (0.5f - 0.5f * std::cos(fPhase * 2.0f)), 0.0f, 0.10f));
      }

      oClip.m_vctChannels = {oRoot, oSpine, oHead, oLeftArm, oRightArm, oLeftLeg, oRightLeg};
      oClip.RecalculateDuration();
      (void)oClip.BindToSkeleton(rSkeleton);
      return oClip;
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
  } // namespace

  bool CAnimationDemo::Initialize(IRenderDevice &oDevice,
                                  Backend eBackend,
                                  std::string *pOutError)
  {
    Shutdown(oDevice);
    if (pOutError)
      pOutError->clear();

    scene::RegisterSceneComponents(m_oRegistry);

    const uint32_t uHwThreads = std::max(1u, std::min(4u, std::thread::hardware_concurrency()));
    if (!m_oJobSystem.Init(uHwThreads))
    {
      SetError(pOutError, "CAnimationDemo failed to initialize CJobSystem.");
      Shutdown(oDevice);
      return false;
    }

    SSkinningConfig oSkinConfig{};
    oSkinConfig.m_uMaxTotalJointsPerFrame = kSkinningDefaultMaxJointsPerFrame;
    oSkinConfig.m_uMaxJointsPerSkeleton = assets::kMaxSkinningJoints;
    oSkinConfig.m_uParallelBatchSize = 1u;
    oSkinConfig.m_uWorkerSlotCount = m_oJobSystem.ThreadSlotCount();
    m_oSkinningSystem.Initialize(oSkinConfig);

    if (!m_oMaterialSystem.Initialize(oDevice))
    {
      SetError(pOutError, "CAnimationDemo failed to initialize CMaterialBindlessSystem.");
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

    // 1. Procedural Skeleton + Clips registered in memory.
    const assets::SkeletonAsset oSkeleton = BuildProceduralHumanoidSkeleton();
    const assets::AnimationClip oWaveClip = BuildWaveClip(oSkeleton);
    const assets::AnimationClip oWalkClip = BuildWalkClip(oSkeleton);
    const assets::AnimationClip oDanceClip = BuildDanceClip(oSkeleton);

    if (!m_oAssetManager.RegisterLoader<assets::SkeletonAsset>(
            ".skel", std::make_unique<CMemoryAssetLoader<assets::SkeletonAsset>>(oSkeleton)))
    {
      SetError(pOutError, "CAnimationDemo failed to register procedural skeleton loader.");
      Shutdown(oDevice);
      return false;
    }

    m_hSkeleton = m_oAssetManager.Load<assets::SkeletonAsset>("procedural_humanoid.skel");
    if (!m_hSkeleton.IsValid())
    {
      SetError(pOutError, "CAnimationDemo failed to load procedural skeleton.");
      Shutdown(oDevice);
      return false;
    }

    if (!m_oAssetManager.RegisterLoader<assets::AnimationClip>(
            ".wave", std::make_unique<CMemoryAssetLoader<assets::AnimationClip>>(oWaveClip)) ||
        !m_oAssetManager.RegisterLoader<assets::AnimationClip>(
            ".walk", std::make_unique<CMemoryAssetLoader<assets::AnimationClip>>(oWalkClip)) ||
        !m_oAssetManager.RegisterLoader<assets::AnimationClip>(
            ".dance", std::make_unique<CMemoryAssetLoader<assets::AnimationClip>>(oDanceClip)))
    {
      SetError(pOutError, "CAnimationDemo failed to register procedural animation clip loaders.");
      Shutdown(oDevice);
      return false;
    }

    m_vctClipHandles.push_back(m_oAssetManager.Load<assets::AnimationClip>("clip0.wave"));
    m_vctClipHandles.push_back(m_oAssetManager.Load<assets::AnimationClip>("clip1.walk"));
    m_vctClipHandles.push_back(m_oAssetManager.Load<assets::AnimationClip>("clip2.dance"));

    // 2. Procedural Skinned Mesh GPU buffers (80-byte SkinnedMeshVertex).
    const assets::MeshAsset oSkinnedMesh = BuildProceduralSkinnedHumanoidMesh();
    std::vector<assets::SkinnedMeshVertex> vctSkinnedVertices;
    oSkinnedMesh.BuildSkinnedVertices(vctSkinnedVertices);

    BufferDesc oSkinnedVbDesc{};
    oSkinnedVbDesc.size = static_cast<std::uint32_t>(vctSkinnedVertices.size() * sizeof(assets::SkinnedMeshVertex));
    oSkinnedVbDesc.usage = BufferUsage::Vertex;
    oSkinnedVbDesc.ring = false;
    oSkinnedVbDesc.initialData = vctSkinnedVertices.data();
    m_oSkinnedVertexBuffer = oDevice.CreateBuffer(oSkinnedVbDesc);

    BufferDesc oSkinnedIbDesc{};
    oSkinnedIbDesc.size = static_cast<std::uint32_t>(oSkinnedMesh.m_vctIndices.size() * sizeof(std::uint32_t));
    oSkinnedIbDesc.usage = BufferUsage::Index;
    oSkinnedIbDesc.ring = false;
    oSkinnedIbDesc.initialData = oSkinnedMesh.m_vctIndices.data();
    m_oSkinnedIndexBuffer = oDevice.CreateBuffer(oSkinnedIbDesc);

    if (!m_oSkinnedVertexBuffer || !m_oSkinnedIndexBuffer)
    {
      SetError(pOutError, "CAnimationDemo failed to create skinned character GPU buffers.");
      Shutdown(oDevice);
      return false;
    }
    m_uSkinnedIndexCount = oSkinnedMesh.IndexCount();

    // 3. Procedural Ground Plane GPU buffers.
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
      SetError(pOutError, "CAnimationDemo failed to create ground plane GPU buffers.");
      Shutdown(oDevice);
      return false;
    }
    m_uPlaneIndexCount = oPlaneMesh.IndexCount();

    if (!MakeProceduralPbrMaterial(oDevice, m_oAssetManager, m_oMaterialSystem,
                                   core::math::Vec4(0.55f, 0.58f, 0.62f, 1.0f), 0.0f, 0.82f,
                                   m_oGroundGpuMaterial, m_oGroundTextures, pOutError))
    {
      Shutdown(oDevice);
      return false;
    }

    // 4. Spawn 5 animated characters with varied clips, speeds, and PBR materials.
    struct SCharacterPreset
    {
      float m_fPosX;
      std::uint32_t m_uClipIndex;
      float m_fSpeed;
      float m_fPhaseOffset;
      core::math::Vec4 m_v4Color;
      float m_fMetallic;
      float m_fRoughness;
    };

    constexpr SCharacterPreset kPresets[] = {
        {-3.6f, 1u, 0.90f, 0.00f, core::math::Vec4(0.90f, 0.42f, 0.22f, 1.0f), 0.85f, 0.30f},
        {-1.8f, 0u, 1.00f, 0.35f, core::math::Vec4(0.18f, 0.78f, 0.72f, 1.0f), 0.15f, 0.38f},
        {0.0f, 2u, 1.00f, 0.00f, core::math::Vec4(0.95f, 0.78f, 0.28f, 1.0f), 0.92f, 0.22f},
        {1.8f, 0u, 1.15f, 0.90f, core::math::Vec4(0.85f, 0.25f, 0.45f, 1.0f), 0.10f, 0.42f},
        {3.6f, 1u, 1.10f, 0.80f, core::math::Vec4(0.32f, 0.52f, 0.95f, 1.0f), 0.70f, 0.28f},
    };

    m_oTransformHierarchy.Reserve(16u, 8u);

    for (const SCharacterPreset &rPreset : kPresets)
    {
      const ecs::Entity hEntity = m_oRegistry.CreateEntity();
      scene::Transform &rTransform = m_oRegistry.Emplace<scene::Transform>(hEntity);
      scene::CTransformHierarchy::SetLocalPosition(rTransform, core::math::Vec3(rPreset.m_fPosX, 0.0f, 0.0f));

      scene::SkinnedMeshRenderer &rSkinned = m_oRegistry.Emplace<scene::SkinnedMeshRenderer>(hEntity);
      rSkinned.m_hSkeleton = m_hSkeleton;
      rSkinned.m_hClip = m_vctClipHandles[rPreset.m_uClipIndex];
      rSkinned.m_fPlaybackTime = rPreset.m_fPhaseOffset;
      rSkinned.m_fPlaybackSpeed = rPreset.m_fSpeed;
      rSkinned.m_bPlaying = true;
      rSkinned.m_bLoop = true;
      rSkinned.m_bVisible = true;
      rSkinned.m_bCastShadows = true;

      SCharacterEntry oEntry{};
      oEntry.m_hEntity = hEntity;
      oEntry.m_uClipIndex = rPreset.m_uClipIndex;
      if (!MakeProceduralPbrMaterial(oDevice, m_oAssetManager, m_oMaterialSystem,
                                     rPreset.m_v4Color, rPreset.m_fMetallic, rPreset.m_fRoughness,
                                     oEntry.m_oGpuMaterial, oEntry.m_oTextures, pOutError))
      {
        Shutdown(oDevice);
        return false;
      }
      m_vctCharacters.push_back(oEntry);
    }

    // 5. Lights (1 directional shadow caster + 2 orbiting point lights).
    m_hDirLight = m_oRegistry.CreateEntity();
    {
      scene::Transform &rT = m_oRegistry.Emplace<scene::Transform>(m_hDirLight);
      scene::CTransformHierarchy::SetLocalRotation(
          rT, core::math::Quat::FromEulerXYZ(core::math::Vec3(-0.72f, 0.55f, 0.0f)));
      m_oRegistry.Emplace<scene::Light>(
          m_hDirLight, scene::Light::MakeDirectional(core::math::Vec3(1.0f, 0.96f, 0.90f), 2.6f, true));
    }

    m_hWarmPointLight = m_oRegistry.CreateEntity();
    {
      scene::Transform &rT = m_oRegistry.Emplace<scene::Transform>(m_hWarmPointLight);
      scene::CTransformHierarchy::SetLocalPosition(rT, core::math::Vec3(-3.0f, 2.2f, 2.5f));
      m_oRegistry.Emplace<scene::Light>(
          m_hWarmPointLight, scene::Light::MakePoint(core::math::Vec3(1.0f, 0.55f, 0.25f), 12.0f, 12.0f, false));
    }

    m_hCoolPointLight = m_oRegistry.CreateEntity();
    {
      scene::Transform &rT = m_oRegistry.Emplace<scene::Transform>(m_hCoolPointLight);
      scene::CTransformHierarchy::SetLocalPosition(rT, core::math::Vec3(3.0f, 2.2f, -2.5f));
      m_oRegistry.Emplace<scene::Light>(
          m_hCoolPointLight, scene::Light::MakePoint(core::math::Vec3(0.25f, 0.65f, 1.0f), 12.0f, 12.0f, false));
    }

    m_oCamera.SetTarget(core::math::Vec3(0.0f, 0.95f, 0.0f));
    m_oCamera.SetDistance(7.2f);
    m_oCamera.SetAngles(0.0f, 0.28f);
    UpdateLights();

    m_bInitialized = true;
    return true;
  }

  void CAnimationDemo::Shutdown(IRenderDevice &oDevice)
  {
    m_oRenderGraph.Reset();
    m_vctCharacters.clear();
    m_vctClipHandles.clear();
    m_hSkeleton = scene::SkeletonHandle::Invalid();
    m_hDirLight = ecs::Entity::Invalid();
    m_hWarmPointLight = ecs::Entity::Invalid();
    m_hCoolPointLight = ecs::Entity::Invalid();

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
    if (m_oSkinnedIndexBuffer)
    {
      oDevice.DestroyBuffer(m_oSkinnedIndexBuffer);
      m_oSkinnedIndexBuffer = {};
    }
    if (m_oSkinnedVertexBuffer)
    {
      oDevice.DestroyBuffer(m_oSkinnedVertexBuffer);
      m_oSkinnedVertexBuffer = {};
    }

    m_uSkinnedIndexCount = 0u;
    m_uPlaneIndexCount = 0u;

    m_oPbrPass.Shutdown(oDevice);
    m_oShadowPass.Shutdown(oDevice);
    m_oMaterialSystem.Shutdown(oDevice);
    m_oAssetManager.UnloadAll();
    m_oRegistry.Clear();
    m_oJobSystem.Shutdown();

    m_fElapsedSeconds = 0.0f;
    m_bPaused = false;
    m_uSelectedClipMode = 0u;
    m_bInitialized = false;
  }

  void CAnimationDemo::HandleControls(IRenderDevice &oDevice)
  {
    if (oDevice.IsKeyPressed(Key::P))
    {
      m_bPaused = !m_bPaused;
      for (const SCharacterEntry &rEntry : m_vctCharacters)
      {
        if (m_oRegistry.Has<scene::SkinnedMeshRenderer>(rEntry.m_hEntity))
          m_oRegistry.Get<scene::SkinnedMeshRenderer>(rEntry.m_hEntity).m_bPlaying = !m_bPaused;
      }
    }

    if (oDevice.IsKeyPressed(Key::R))
    {
      for (const SCharacterEntry &rEntry : m_vctCharacters)
      {
        if (m_oRegistry.Has<scene::SkinnedMeshRenderer>(rEntry.m_hEntity))
          m_oRegistry.Get<scene::SkinnedMeshRenderer>(rEntry.m_hEntity).m_fPlaybackTime = 0.0f;
      }
    }

    bool bClipChanged = false;
    if (oDevice.IsKeyPressed(Key::Right))
    {
      m_uSelectedClipMode = (m_uSelectedClipMode + 1u) % 4u;
      bClipChanged = true;
    }
    else if (oDevice.IsKeyPressed(Key::Left))
    {
      m_uSelectedClipMode = (m_uSelectedClipMode + 3u) % 4u;
      bClipChanged = true;
    }

    if (bClipChanged)
    {
      for (const SCharacterEntry &rEntry : m_vctCharacters)
      {
        if (!m_oRegistry.Has<scene::SkinnedMeshRenderer>(rEntry.m_hEntity))
          continue;
        scene::SkinnedMeshRenderer &rSkinned = m_oRegistry.Get<scene::SkinnedMeshRenderer>(rEntry.m_hEntity);
        const std::uint32_t uClipIdx =
            (m_uSelectedClipMode == 0u) ? rEntry.m_uClipIndex : (m_uSelectedClipMode - 1u);
        rSkinned.m_hClip = m_vctClipHandles[uClipIdx];
      }
    }
  }

  void CAnimationDemo::UpdateLights() noexcept
  {
    if (scene::Transform *pWarmTr = m_oRegistry.TryGet<scene::Transform>(m_hWarmPointLight))
    {
      scene::CTransformHierarchy::SetLocalPosition(
          *pWarmTr,
          core::math::Vec3(4.8f * std::cos(m_fElapsedSeconds * 0.65f),
                           2.1f + 0.4f * std::sin(m_fElapsedSeconds * 1.1f),
                           2.8f * std::sin(m_fElapsedSeconds * 0.65f)));
    }

    if (scene::Transform *pCoolTr = m_oRegistry.TryGet<scene::Transform>(m_hCoolPointLight))
    {
      scene::CTransformHierarchy::SetLocalPosition(
          *pCoolTr,
          core::math::Vec3(-4.8f * std::cos(m_fElapsedSeconds * 0.55f),
                           2.1f + 0.4f * std::cos(m_fElapsedSeconds * 0.9f),
                           -2.8f * std::sin(m_fElapsedSeconds * 0.55f)));
    }

    m_oTransformHierarchy.UpdateWorldTransforms(m_oRegistry);

    SLightSyncConfig oSyncConfig{};
    oSyncConfig.m_v3AmbientColor = core::math::Vec3(0.16f, 0.20f, 0.28f);
    oSyncConfig.m_fAmbientIntensity = 0.15f;
    (void)CLightSyncSystem::SyncFromRegistry(m_oRegistry, m_oLightScene, oSyncConfig);
  }

  bool CAnimationDemo::RenderFrame(IRenderDevice &oDevice, float fDeltaSeconds, CImGuiPass *pImGuiPass)
  {
    if (!m_bInitialized)
      return false;

    const bool bUseImGui = (pImGuiPass != nullptr && pImGuiPass->IsInitialized());
    const bool bAllowMouseInput = !bUseImGui || !pImGuiPass->WantCaptureMouse();
    const bool bAllowKeyboardInput = !bUseImGui || !pImGuiPass->WantCaptureKeyboard();

    m_oCamera.Update(fDeltaSeconds, oDevice, bAllowMouseInput, bAllowKeyboardInput);
    if (bAllowKeyboardInput)
      HandleControls(oDevice);

    const float fSafeDelta = std::max(0.0f, fDeltaSeconds);
    if (!m_bPaused)
      m_fElapsedSeconds += fSafeDelta;

    UpdateLights();

    // 1. Evaluate all skeletal animation palettes in parallel (CSkinningSystem + CJobSystem).
    m_oLastSkinningStats = m_oSkinningSystem.Update(m_oRegistry, m_oAssetManager, fSafeDelta, &m_oJobSystem);

    const core::math::Mat4 *pPaletteData = m_oSkinningSystem.GetPaletteData();
    const std::uint32_t uPaletteCount = m_oSkinningSystem.GetPaletteMatrixCount();

    const int iWidth = oDevice.GetScreenWidth();
    const int iHeight = oDevice.GetScreenHeight();
    const float fAspect =
        (iWidth > 0 && iHeight > 0) ? (static_cast<float>(iWidth) / static_cast<float>(iHeight)) : 1.0f;
    const core::math::Mat4 m4ViewProj = m_oCamera.GetViewProjectionMatrix(fAspect);
    const core::math::Vec3 v3Eye = m_oCamera.GetEyePosition();

    // 2. Directional shadow pass (skinned casters cast animated shadows onto the floor).
    SDirectionalShadowFrustumDesc oShadowFrustum{};
    oShadowFrustum.m_v3FocusCenter = core::math::Vec3(0.0f, 0.7f, 0.0f);
    oShadowFrustum.m_fHalfExtentX = 8.0f;
    oShadowFrustum.m_fHalfExtentY = 8.0f;
    oShadowFrustum.m_fBackDistance = 20.0f;
    oShadowFrustum.m_fForwardDistance = 20.0f;
    m_oShadowPass.BeginPass(m_oLightScene, oShadowFrustum);
    m_oShadowPass.SetSkinningPalette(pPaletteData, uPaletteCount);

    for (const SCharacterEntry &rEntry : m_vctCharacters)
    {
      if (!m_oRegistry.Has<scene::Transform>(rEntry.m_hEntity) ||
          !m_oRegistry.Has<scene::SkinnedMeshRenderer>(rEntry.m_hEntity))
        continue;

      const scene::Transform &rTransform = m_oRegistry.Get<scene::Transform>(rEntry.m_hEntity);
      const scene::SkinnedMeshRenderer &rSkinned = m_oRegistry.Get<scene::SkinnedMeshRenderer>(rEntry.m_hEntity);
      if (!rSkinned.m_bVisible || !rSkinned.m_bCastShadows || !rSkinned.HasValidPaletteSlice())
        continue;

      SShadowDrawItem oCaster{};
      oCaster.m_oVertices = {m_oSkinnedVertexBuffer, 0u, m_oSkinnedVertexBuffer.size};
      oCaster.m_oIndices = {m_oSkinnedIndexBuffer, 0u, m_oSkinnedIndexBuffer.size};
      oCaster.m_eIndexType = IndexType::U32;
      oCaster.m_uIndexCount = m_uSkinnedIndexCount;
      oCaster.m_m4WorldMatrix = rTransform.m_m4WorldMatrix;
      oCaster.m_bDoubleSided = false;
      oCaster.m_bCastShadows = true;
      oCaster.m_bSkinned = true;
      oCaster.m_uSkinningOffset = rSkinned.m_uPaletteOffset;
      oCaster.m_uSkinningJointCount = rSkinned.m_uJointCount;
      (void)m_oShadowPass.SubmitDraw(oCaster);
    }

    // 3. PBR pass (skinned characters + static ground plane).
    m_oPbrPass.BeginPass(m_oLightScene, m4ViewProj, v3Eye);
    m_oPbrPass.SetDirectionalShadowData(m_oShadowPass.GetGpuShadowData(), m_oShadowPass.GetShadowDepthTexture());
    m_oPbrPass.SetSkinningPalette(pPaletteData, uPaletteCount);

    for (const SCharacterEntry &rEntry : m_vctCharacters)
    {
      if (!m_oRegistry.Has<scene::Transform>(rEntry.m_hEntity) ||
          !m_oRegistry.Has<scene::SkinnedMeshRenderer>(rEntry.m_hEntity))
        continue;

      const scene::Transform &rTransform = m_oRegistry.Get<scene::Transform>(rEntry.m_hEntity);
      const scene::SkinnedMeshRenderer &rSkinned = m_oRegistry.Get<scene::SkinnedMeshRenderer>(rEntry.m_hEntity);
      if (!rSkinned.m_bVisible || !rSkinned.HasValidPaletteSlice())
        continue;

      const std::uint32_t uMatIdx = m_oPbrPass.AddMaterial(rEntry.m_oGpuMaterial);
      if (uMatIdx == kInvalidBindlessIndex)
        break;

      SPbrDrawItem oItem{};
      oItem.m_oVertices = {m_oSkinnedVertexBuffer, 0u, m_oSkinnedVertexBuffer.size};
      oItem.m_oIndices = {m_oSkinnedIndexBuffer, 0u, m_oSkinnedIndexBuffer.size};
      oItem.m_eIndexType = IndexType::U32;
      oItem.m_uIndexCount = m_uSkinnedIndexCount;
      oItem.m_m4WorldMatrix = rTransform.m_m4WorldMatrix;
      oItem.m_uMaterialIndex = uMatIdx;
      oItem.m_bDoubleSided = false;
      oItem.m_oTextures = rEntry.m_oTextures;
      oItem.m_bSkinned = true;
      oItem.m_uSkinningOffset = rSkinned.m_uPaletteOffset;
      oItem.m_uSkinningJointCount = rSkinned.m_uJointCount;
      (void)m_oPbrPass.SubmitDraw(oItem);
    }

    {
      const std::uint32_t uPlaneMatIdx = m_oPbrPass.AddMaterial(m_oGroundGpuMaterial);
      if (uPlaneMatIdx != kInvalidBindlessIndex)
      {
        SPbrDrawItem oPlaneItem{};
        oPlaneItem.m_oVertices = {m_oPlaneVertexBuffer, 0u, m_oPlaneVertexBuffer.size};
        oPlaneItem.m_oIndices = {m_oPlaneIndexBuffer, 0u, m_oPlaneIndexBuffer.size};
        oPlaneItem.m_eIndexType = IndexType::U32;
        oPlaneItem.m_uIndexCount = m_uPlaneIndexCount;
        oPlaneItem.m_m4WorldMatrix = core::math::Mat4::Identity();
        oPlaneItem.m_uMaterialIndex = uPlaneMatIdx;
        oPlaneItem.m_bDoubleSided = false;
        oPlaneItem.m_oTextures = m_oGroundTextures;
        (void)m_oPbrPass.SubmitDraw(oPlaneItem);
      }
    }

    // 4. RenderGraph compilation & execution.
    m_oRenderGraph.Reset();
    const RGResourceHandle hBackbuffer =
        m_oRenderGraph.ImportBackbuffer("Backbuffer", EResourceState::Present, EResourceState::Present);
    const RGResourceHandle hDepth =
        m_oRenderGraph.ImportDepthTexture("MainDepth", {}, EResourceState::Undefined, EResourceState::Undefined);
    const RGResourceHandle hShadowMap = m_oShadowPass.AddToRenderGraph(m_oRenderGraph, "DirectionalShadowPass");

    m_oPbrPass.AddToRenderGraph(m_oRenderGraph, hBackbuffer, hDepth, ELoadOp::Clear, Color{16, 20, 28, 255},
                                ELoadOp::Clear, "PbrAnimationPass", hShadowMap);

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
