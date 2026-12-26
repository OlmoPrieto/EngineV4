#include "editor/ViewportPicking.h"

#include "assets/AssetManager.h"
#include "assets/MeshAsset.h"
#include "core/math/Vec4.h"
#include "editor/TransformGizmoContext.h"
#include "scene/MeshRenderer.h"
#include "scene/Transform.h"

#include <cmath>
#include <limits>

namespace editor
{

namespace
{

constexpr float kParallelEpsilon = 1.0e-8f;
constexpr float kMinDirectionLenSq = 1.0e-12f;
constexpr float kMinClipW = 1.0e-7f;

[[nodiscard]] bool IsFiniteVec3(const core::math::Vec3& _v3Value) noexcept
{
  return std::isfinite(_v3Value.m_fX) &&
         std::isfinite(_v3Value.m_fY) &&
         std::isfinite(_v3Value.m_fZ);
}

[[nodiscard]] bool IsFiniteAABB(const core::math::AABB& _rBox) noexcept
{
  return IsFiniteVec3(_rBox.m_v3Min) && IsFiniteVec3(_rBox.m_v3Max);
}

} // namespace

bool IntersectRayAABB(
    const SRay& _rRay,
    const core::math::AABB& _rBox,
    float& _rOutDistance) noexcept
{
  if (!_rBox.IsValid() || !IsFiniteAABB(_rBox) ||
      !IsFiniteVec3(_rRay.m_v3Origin) || !IsFiniteVec3(_rRay.m_v3Direction))
  {
    return false;
  }

  if (_rRay.m_v3Direction.LengthSquared() <= kMinDirectionLenSq)
  {
    return false;
  }

  float fTMin = 0.0f;
  float fTMax = std::numeric_limits<float>::infinity();

  for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
  {
    const float fOrigin = _rRay.m_v3Origin[uAxis];
    const float fDir = _rRay.m_v3Direction[uAxis];
    const float fMin = _rBox.m_v3Min[uAxis];
    const float fMax = _rBox.m_v3Max[uAxis];

    if (std::fabs(fDir) < kParallelEpsilon)
    {
      if (fOrigin < fMin || fOrigin > fMax)
      {
        return false;
      }
      continue;
    }

    const float fInvDir = 1.0f / fDir;
    float fT1 = (fMin - fOrigin) * fInvDir;
    float fT2 = (fMax - fOrigin) * fInvDir;
    if (fT1 > fT2)
    {
      const float fTmp = fT1;
      fT1 = fT2;
      fT2 = fTmp;
    }

    if (fT1 > fTMin)
    {
      fTMin = fT1;
    }
    if (fT2 < fTMax)
    {
      fTMax = fT2;
    }

    if (fTMin > fTMax)
    {
      return false;
    }
  }

  if (fTMax < 0.0f || !std::isfinite(fTMin))
  {
    return false;
  }

  _rOutDistance = (fTMin >= 0.0f) ? fTMin : 0.0f;
  return true;
}

bool BuildViewportRay(
    float _fMouseX,
    float _fMouseY,
    const SGizmoViewportRect& _oViewportRect,
    const core::math::Mat4& _m4View,
    const core::math::Mat4& _m4Projection,
    SRay& _rOutRay) noexcept
{
  if (!std::isfinite(_fMouseX) || !std::isfinite(_fMouseY) ||
      !std::isfinite(_oViewportRect.m_fX) || !std::isfinite(_oViewportRect.m_fY) ||
      !std::isfinite(_oViewportRect.m_fWidth) || !std::isfinite(_oViewportRect.m_fHeight) ||
      _oViewportRect.m_fWidth < 1.0f || _oViewportRect.m_fHeight < 1.0f)
  {
    return false;
  }

  const core::math::Mat4 m4ViewProj = _m4Projection * _m4View;
  core::math::Mat4 m4InvViewProj = core::math::Mat4::Identity();
  if (!m4ViewProj.TryInverse(m4InvViewProj))
  {
    return false;
  }

  const float fU = (_fMouseX - _oViewportRect.m_fX) / _oViewportRect.m_fWidth;
  const float fV = (_fMouseY - _oViewportRect.m_fY) / _oViewportRect.m_fHeight;
  const float fNdcX = fU * 2.0f - 1.0f;
  const float fNdcY = 1.0f - fV * 2.0f;

  // Reverse-Z: z_ndc = 1.0f is near plane, z_ndc = 0.5f is a numerically stable point further along the ray.
  const core::math::Vec4 v4Near = m4InvViewProj * core::math::Vec4(fNdcX, fNdcY, 1.0f, 1.0f);
  const core::math::Vec4 v4Mid = m4InvViewProj * core::math::Vec4(fNdcX, fNdcY, 0.5f, 1.0f);

  if (std::fabs(v4Near.m_fW) <= kMinClipW || std::fabs(v4Mid.m_fW) <= kMinClipW ||
      !std::isfinite(v4Near.m_fW) || !std::isfinite(v4Mid.m_fW))
  {
    return false;
  }

  const core::math::Vec3 v3Near = v4Near.XYZ() / v4Near.m_fW;
  const core::math::Vec3 v3Mid = v4Mid.XYZ() / v4Mid.m_fW;
  if (!IsFiniteVec3(v3Near) || !IsFiniteVec3(v3Mid))
  {
    return false;
  }

  const core::math::Vec3 v3Delta = v3Mid - v3Near;
  const float fLenSq = v3Delta.LengthSquared();
  if (fLenSq <= kMinDirectionLenSq || !std::isfinite(fLenSq))
  {
    return false;
  }

  _rOutRay.m_v3Origin = v3Near;
  _rOutRay.m_v3Direction = v3Delta / std::sqrt(fLenSq);
  return true;
}

bool ComputeEntityWorldAABB(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    const core::math::AABB& _rLocalBox,
    core::math::AABB& _rOutWorldBox) noexcept
{
  if (!_rLocalBox.IsValid() || !IsFiniteAABB(_rLocalBox))
  {
    return false;
  }

  core::math::Mat4 m4World = core::math::Mat4::Identity();
  if (!ComputeEntityWorldMatrix(_rRegistry, _hEntity, m4World))
  {
    return false;
  }

  const core::math::AABB oWorldBox = _rLocalBox.Transform(m4World);
  if (!oWorldBox.IsValid() || !IsFiniteAABB(oWorldBox))
  {
    return false;
  }

  _rOutWorldBox = oWorldBox;
  return true;
}

SRaycastHit PickEntityByRay(
    const ecs::CRegistry& _rRegistry,
    const SRay& _rRay,
    const assets::CAssetManager* _pAssetManager) noexcept
{
  SRaycastHit oBestHit{};
  if (!IsFiniteVec3(_rRay.m_v3Origin) || !IsFiniteVec3(_rRay.m_v3Direction) ||
      _rRay.m_v3Direction.LengthSquared() <= kMinDirectionLenSq)
  {
    return oBestHit;
  }

  constexpr core::math::AABB kUnitCubeBox(
      core::math::Vec3(-0.5f, -0.5f, -0.5f),
      core::math::Vec3(0.5f, 0.5f, 0.5f));

  float fBestDistance = std::numeric_limits<float>::infinity();

  _rRegistry.View<const scene::Transform, const scene::MeshRenderer>().Each(
      [&](ecs::Entity _hEntity, const scene::Transform&, const scene::MeshRenderer& _rMesh) {
        if (!_rMesh.m_bVisible)
        {
          return;
        }

        core::math::AABB oLocalBox = kUnitCubeBox;
        if (_pAssetManager != nullptr && _rMesh.m_hMesh.IsValid())
        {
          const assets::MeshAsset* pMesh = _pAssetManager->Get(_rMesh.m_hMesh);
          if (pMesh != nullptr && pMesh->m_oLocalBounds.IsValid() && IsFiniteAABB(pMesh->m_oLocalBounds))
          {
            oLocalBox = pMesh->m_oLocalBounds;
          }
        }

        core::math::AABB oWorldBox{};
        if (!ComputeEntityWorldAABB(_rRegistry, _hEntity, oLocalBox, oWorldBox))
        {
          return;
        }

        float fHitDistance = 0.0f;
        if (IntersectRayAABB(_rRay, oWorldBox, fHitDistance) && fHitDistance < fBestDistance)
        {
          fBestDistance = fHitDistance;
          oBestHit.m_hEntity = _hEntity;
          oBestHit.m_fDistance = fHitDistance;
          oBestHit.m_v3Point = _rRay.m_v3Origin + _rRay.m_v3Direction * fHitDistance;
          oBestHit.m_bHit = true;
        }
      });

  return oBestHit;
}

} // namespace editor
