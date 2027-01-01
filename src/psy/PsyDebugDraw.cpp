#include "psy/PsyDebugDraw.h"

#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "psy/PsyEmitter.h"

#include <algorithm>
#include <cmath>

namespace psy
{

namespace
{

void DrawCircleInWorld(
    render::CDebugDraw& _rDebugDraw,
    const core::math::Mat4& _rm4World,
    const core::math::Vec3& _rv3LocalCenter,
    float _fRadiusX,
    float _fRadiusZ,
    uint32_t _uSegments,
    render::Color _oColor) noexcept
{
  if ((_fRadiusX <= 0.0f) && (_fRadiusZ <= 0.0f))
  {
    return;
  }

  const uint32_t uSegs = std::max(6u, _uSegments);
  const float fStep = core::math::kTwoPi / static_cast<float>(uSegs);

  core::math::Vec3 v3Prev = _rm4World.TransformPoint(
      _rv3LocalCenter + core::math::Vec3(_fRadiusX, 0.0f, 0.0f));

  for (uint32_t i = 1u; i <= uSegs; ++i)
  {
    const float fAngle = fStep * static_cast<float>(i);
    const core::math::Vec3 v3Curr = _rm4World.TransformPoint(
        _rv3LocalCenter + core::math::Vec3(std::cos(fAngle) * _fRadiusX, 0.0f, std::sin(fAngle) * _fRadiusZ));
    (void)_rDebugDraw.DrawLine(v3Prev, v3Curr, _oColor);
    v3Prev = v3Curr;
  }
}

void DrawEmitterShapeDebug(
    render::CDebugDraw& _rDebugDraw,
    const SEmitterShapeDesc& _roShape,
    const core::math::Mat4& _rm4WorldTransform,
    const core::math::Quat& _rqWorldRotation,
    const core::math::Vec3& _rv3Scale,
    uint32_t _uCircleSegments,
    render::Color _oColor) noexcept
{
  const core::math::Vec3 v3WorldCenter = _rm4WorldTransform.TransformPoint(_roShape.m_v3LocalOffset);
  const float fMaxScale = std::max({_rv3Scale.m_fX, _rv3Scale.m_fY, _rv3Scale.m_fZ});

  switch (_roShape.m_eType)
  {
    case EEmitterShapeType::Point:
    {
      const float fHalf = 0.12f;
      (void)_rDebugDraw.DrawLine(
          v3WorldCenter - core::math::Vec3(fHalf, 0.0f, 0.0f),
          v3WorldCenter + core::math::Vec3(fHalf, 0.0f, 0.0f),
          _oColor);
      (void)_rDebugDraw.DrawLine(
          v3WorldCenter - core::math::Vec3(0.0f, fHalf, 0.0f),
          v3WorldCenter + core::math::Vec3(0.0f, fHalf, 0.0f),
          _oColor);
      (void)_rDebugDraw.DrawLine(
          v3WorldCenter - core::math::Vec3(0.0f, 0.0f, fHalf),
          v3WorldCenter + core::math::Vec3(0.0f, 0.0f, fHalf),
          _oColor);
      break;
    }

    case EEmitterShapeType::Sphere:
    {
      const float fRadius = std::max(0.01f, _roShape.m_fRadius * fMaxScale);
      _rDebugDraw.DrawSphere(v3WorldCenter, fRadius, _oColor, _uCircleSegments);
      break;
    }

    case EEmitterShapeType::Box:
    {
      const core::math::Vec3 v3HalfExtents(
          std::max(0.005f, _roShape.m_v3BoxHalfExtents.m_fX * _rv3Scale.m_fX),
          std::max(0.005f, _roShape.m_v3BoxHalfExtents.m_fY * _rv3Scale.m_fY),
          std::max(0.005f, _roShape.m_v3BoxHalfExtents.m_fZ * _rv3Scale.m_fZ));
      _rDebugDraw.DrawOBB(v3WorldCenter, v3HalfExtents, _rqWorldRotation, _oColor);
      break;
    }

    case EEmitterShapeType::Cone:
    {
      const float fBaseRadius = std::max(0.0f, _roShape.m_fRadius);
      const float fLength = std::max(0.01f, _roShape.m_fConeLength);
      const float fHalfAngle = core::math::Clamp(_roShape.m_fConeAngleRad, 0.0f, 1.5f);
      const float fTopRadius = fBaseRadius + std::tan(fHalfAngle) * fLength;

      const core::math::Vec3 v3BaseCenter = _roShape.m_v3LocalOffset;
      const core::math::Vec3 v3TopCenter = _roShape.m_v3LocalOffset + core::math::Vec3(0.0f, fLength, 0.0f);

      if (fBaseRadius > 1.0e-4f)
      {
        DrawCircleInWorld(
            _rDebugDraw, _rm4WorldTransform, v3BaseCenter, fBaseRadius, fBaseRadius, _uCircleSegments, _oColor);
      }
      DrawCircleInWorld(
          _rDebugDraw, _rm4WorldTransform, v3TopCenter, fTopRadius, fTopRadius, _uCircleSegments, _oColor);

      const core::math::Vec3 av3Dirs[4] = {
          core::math::Vec3(1.0f, 0.0f, 0.0f),
          core::math::Vec3(-1.0f, 0.0f, 0.0f),
          core::math::Vec3(0.0f, 0.0f, 1.0f),
          core::math::Vec3(0.0f, 0.0f, -1.0f)};
      for (const core::math::Vec3& rv3Dir : av3Dirs)
      {
        const core::math::Vec3 v3From = _rm4WorldTransform.TransformPoint(v3BaseCenter + rv3Dir * fBaseRadius);
        const core::math::Vec3 v3To = _rm4WorldTransform.TransformPoint(v3TopCenter + rv3Dir * fTopRadius);
        (void)_rDebugDraw.DrawLine(v3From, v3To, _oColor);
      }
      break;
    }

    case EEmitterShapeType::Ring:
    {
      const float fOuter = std::max(0.01f, _roShape.m_fRadius);
      const float fInner = core::math::Clamp(_roShape.m_fInnerRadius, 0.0f, fOuter);
      DrawCircleInWorld(
          _rDebugDraw, _rm4WorldTransform, _roShape.m_v3LocalOffset, fOuter, fOuter, _uCircleSegments, _oColor);
      if (fInner > 1.0e-4f)
      {
        DrawCircleInWorld(
            _rDebugDraw, _rm4WorldTransform, _roShape.m_v3LocalOffset, fInner, fInner, _uCircleSegments, _oColor);
      }
      break;
    }
  }
}

} // namespace

void DrawParticleSystemDebug(
    render::CDebugDraw& _rDebugDraw,
    const CParticleSystemInstance& _roInstance,
    const SPsyDebugDrawOptions& _roOptions) noexcept
{
  const CParticleSystemAsset* pAsset = _roInstance.GetAsset();
  if (!_roInstance.IsInitialized() || (pAsset == nullptr))
  {
    return;
  }

  const core::math::Mat4& rm4World = _roInstance.GetWorldTransform();
  const core::math::Mat4 m4NoScale = RemoveTransformScale(rm4World);
  const core::math::Quat qWorldRot = core::math::Quat::FromMat4(m4NoScale);
  const core::math::Vec3 v3Scale = ExtractTransformScale(rm4World);
  const core::math::Vec3 v3Origin = rm4World.TransformPoint(core::math::Vec3::Zero());

  if (_roOptions.m_bDrawSystemBounds)
  {
    const EBoundsMode eBoundsMode = pAsset->GetConfig().m_eBoundsMode;
    render::Color oBoxColor = (eBoundsMode == EBoundsMode::Fixed)
                                  ? _roOptions.m_oFixedBoundsColor
                                  : _roOptions.m_oDynamicBoundsColor;
    if (_roInstance.IsFrustumCulled())
    {
      oBoxColor = _roOptions.m_oCulledBoundsColor;
    }
    _rDebugDraw.DrawAABB(_roInstance.GetWorldBounds(), oBoxColor);
  }

  if (_roOptions.m_bDrawEmitterOrigins)
  {
    _rDebugDraw.DrawAxes(v3Origin, qWorldRot, _roOptions.m_fOriginAxisLength);
  }

  const uint32_t uSetCount = _roInstance.GetSetCount();
  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const SParticleSetRuntimeState* pSetState = _roInstance.GetSetState(uSetIdx);
    const SParticleSetAssetDesc* pSetDesc = pAsset->GetSet(uSetIdx);
    if ((pSetState == nullptr) || (pSetDesc == nullptr))
    {
      continue;
    }

    if (_roOptions.m_bDrawSetBounds && pSetState->m_bHasActiveBounds)
    {
      _rDebugDraw.DrawAABB(pSetState->m_oWorldBounds, _roOptions.m_oSetBoundsColor);
    }

    if (_roOptions.m_bDrawEmitterShapes)
    {
      for (const SParticleEmitterBinding& roBind : pSetDesc->m_vctEmitters)
      {
        if ((roBind.m_pfncEmit == &ExecutePsyEmitter) && (roBind.m_pPayload != nullptr))
        {
          const auto* pEmitterDesc = static_cast<const SPsyEmitterDesc*>(roBind.m_pPayload);
          DrawEmitterShapeDebug(
              _rDebugDraw,
              pEmitterDesc->m_oShape,
              rm4World,
              qWorldRot,
              v3Scale,
              _roOptions.m_uCircleSegments,
              _roOptions.m_oEmitterShapeColor);
        }
      }
    }
  }
}

void DrawParticleSystemsDebug(
    render::CDebugDraw& _rDebugDraw,
    const ecs::CRegistry& _rRegistry,
    const CParticleSystemEcsSystem& _rPsySystem,
    const SPsyDebugDrawOptions& _roOptions) noexcept
{
  for (auto [hEntity, roComp] : _rRegistry.View<const ParticleSystemComponent>())
  {
    if (!roComp.m_bDebugDrawBounds && !roComp.m_bDebugDrawEmitters)
    {
      continue;
    }

    const CParticleSystemInstance* pInstance = _rPsySystem.TryGetInstance(_rRegistry, hEntity);
    if (pInstance == nullptr)
    {
      continue;
    }

    SPsyDebugDrawOptions oLocalOpts = _roOptions;
    oLocalOpts.m_bDrawSystemBounds = _roOptions.m_bDrawSystemBounds && roComp.m_bDebugDrawBounds;
    oLocalOpts.m_bDrawSetBounds = _roOptions.m_bDrawSetBounds && roComp.m_bDebugDrawBounds;
    oLocalOpts.m_bDrawEmitterOrigins = _roOptions.m_bDrawEmitterOrigins && roComp.m_bDebugDrawEmitters;
    oLocalOpts.m_bDrawEmitterShapes = _roOptions.m_bDrawEmitterShapes && roComp.m_bDebugDrawEmitters;

    DrawParticleSystemDebug(_rDebugDraw, *pInstance, oLocalOpts);
  }
}

} // namespace psy
