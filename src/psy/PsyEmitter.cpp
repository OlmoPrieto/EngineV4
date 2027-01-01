#include "psy/PsyEmitter.h"

#include "psy/PsySubEmitter.h"

#include "psy/PsyExpression.h"
#include "psy/PsyRenderTypes.h"
#include "psy/PsySamplers.h"

#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec4.h"
#include "psy/PsyModules.h"

#include <cmath>
#include <cstring>
#include <string_view>

namespace psy
{

namespace
{

[[nodiscard]] inline bool IsFiniteFloat(float _fVal) noexcept
{
  return std::isfinite(_fVal);
}

[[nodiscard]] inline float SanitizeNonNegative(float _fVal, float _fFallback = 0.0f) noexcept
{
  return (std::isfinite(_fVal) && (_fVal >= 0.0f)) ? _fVal : _fFallback;
}

[[nodiscard]] inline core::math::Vec3 SanitizeVec3(
    const core::math::Vec3& _rv3,
    const core::math::Vec3& _rv3Fallback = core::math::Vec3::Zero()) noexcept
{
  return core::math::Vec3(
      std::isfinite(_rv3.m_fX) ? _rv3.m_fX : _rv3Fallback.m_fX,
      std::isfinite(_rv3.m_fY) ? _rv3.m_fY : _rv3Fallback.m_fY,
      std::isfinite(_rv3.m_fZ) ? _rv3.m_fZ : _rv3Fallback.m_fZ);
}

[[nodiscard]] inline core::math::Vec3 RotateByOrthonormalInverse(
    const core::math::Mat4& _rm4NoScale,
    const core::math::Vec3& _rv3Dir) noexcept
{
  const core::math::Vec4& rv4Col0 = _rm4NoScale[0u];
  const core::math::Vec4& rv4Col1 = _rm4NoScale[1u];
  const core::math::Vec4& rv4Col2 = _rm4NoScale[2u];
  return core::math::Vec3(
      (rv4Col0.m_fX * _rv3Dir.m_fX) + (rv4Col0.m_fY * _rv3Dir.m_fY) + (rv4Col0.m_fZ * _rv3Dir.m_fZ),
      (rv4Col1.m_fX * _rv3Dir.m_fX) + (rv4Col1.m_fY * _rv3Dir.m_fY) + (rv4Col1.m_fZ * _rv3Dir.m_fZ),
      (rv4Col2.m_fX * _rv3Dir.m_fX) + (rv4Col2.m_fY * _rv3Dir.m_fY) + (rv4Col2.m_fZ * _rv3Dir.m_fZ));
}

[[nodiscard]] inline core::math::Vec3 SampleBoxSurfacePoint(
    const core::math::Vec3& _rv3Half,
    CPcg32& _roRng,
    core::math::Vec3& _rv3OutNormal) noexcept
{
  const float fHx = _rv3Half.m_fX;
  const float fHy = _rv3Half.m_fY;
  const float fHz = _rv3Half.m_fZ;

  const float fAreaYZ = fHy * fHz;
  const float fAreaXZ = fHx * fHz;
  const float fAreaXY = fHx * fHy;
  const float fTotalArea = fAreaYZ + fAreaXZ + fAreaXY;

  const float fSign = ((_roRng.NextUInt32() & 1u) != 0u) ? 1.0f : -1.0f;

  if (fTotalArea > 1.0e-12f)
  {
    const float fPick = _roRng.NextFloat01() * fTotalArea;
    if (fPick < fAreaYZ)
    {
      _rv3OutNormal = core::math::Vec3(fSign, 0.0f, 0.0f);
      return core::math::Vec3(
          fSign * fHx,
          _roRng.NextFloatBipolar() * fHy,
          _roRng.NextFloatBipolar() * fHz);
    }
    if (fPick < (fAreaYZ + fAreaXZ))
    {
      _rv3OutNormal = core::math::Vec3(0.0f, fSign, 0.0f);
      return core::math::Vec3(
          _roRng.NextFloatBipolar() * fHx,
          fSign * fHy,
          _roRng.NextFloatBipolar() * fHz);
    }
    _rv3OutNormal = core::math::Vec3(0.0f, 0.0f, fSign);
    return core::math::Vec3(
        _roRng.NextFloatBipolar() * fHx,
        _roRng.NextFloatBipolar() * fHy,
        fSign * fHz);
  }

  // Degenerate box (line or point): sample along any non-zero axis so boundary invariant holds.
  if (fHx > 0.0f)
  {
    _rv3OutNormal = core::math::Vec3(fSign, 0.0f, 0.0f);
    return core::math::Vec3(_roRng.NextFloatBipolar() * fHx, 0.0f, 0.0f);
  }
  if (fHy > 0.0f)
  {
    _rv3OutNormal = core::math::Vec3(0.0f, fSign, 0.0f);
    return core::math::Vec3(0.0f, _roRng.NextFloatBipolar() * fHy, 0.0f);
  }
  if (fHz > 0.0f)
  {
    _rv3OutNormal = core::math::Vec3(0.0f, 0.0f, fSign);
    return core::math::Vec3(0.0f, 0.0f, _roRng.NextFloatBipolar() * fHz);
  }

  _rv3OutNormal = core::math::Vec3::UnitY();
  return core::math::Vec3::Zero();
}

[[nodiscard]] const SPsyModuleParam* FindModuleParam(
    const SPsyModuleDesc& _roMod,
    std::string_view _svName) noexcept
{
  for (const SPsyModuleParam& roParam : _roMod.m_vctParams)
  {
    if (roParam.m_sName == _svName)
    {
      return &roParam;
    }
  }
  return nullptr;
}

[[nodiscard]] core::math::Vec3 ParamToVec3(const SPsyModuleParam& _roParam) noexcept
{
  if (_roParam.m_uComponentCount == 1u)
  {
    return core::math::Vec3(_roParam.m_v4Value.m_fX);
  }
  return core::math::Vec3(
      _roParam.m_v4Value.m_fX,
      _roParam.m_v4Value.m_fY,
      _roParam.m_v4Value.m_fZ);
}

[[nodiscard]] constexpr size_t AlignPayloadSize16(size_t _uBytes) noexcept
{
  return ((_uBytes + sizeof(SPsyPayloadBlock16) - 1u) / sizeof(SPsyPayloadBlock16)) *
         sizeof(SPsyPayloadBlock16);
}

enum class ERecognizedModuleKind : uint8_t
{
  Unknown = 0u,
  Emitter = 1u,
  InitLifetime = 2u,
  InitColor = 3u,
  InitSize = 4u,
  InitVelocity = 5u,
  UpdateGravity = 6u,
  UpdateDrag = 7u
};

[[nodiscard]] ERecognizedModuleKind ClassifyDeclarativeModule(const SPsyModuleDesc& _roMod) noexcept
{
  if ((_roMod.m_eStage == EPsyModuleStage::Emitter) &&
      ((_roMod.m_sType == "Emitter") || (_roMod.m_sType == "PsyEmitter")))
  {
    return ERecognizedModuleKind::Emitter;
  }

  if (_roMod.m_eStage == EPsyModuleStage::Initializer)
  {
    if (_roMod.m_sType == "InitLifetime")
    {
      return ERecognizedModuleKind::InitLifetime;
    }
    if (_roMod.m_sType == "InitColor")
    {
      return ERecognizedModuleKind::InitColor;
    }
    if (_roMod.m_sType == "InitSize")
    {
      return ERecognizedModuleKind::InitSize;
    }
    if (_roMod.m_sType == "InitVelocity")
    {
      return ERecognizedModuleKind::InitVelocity;
    }
  }

  if (_roMod.m_eStage == EPsyModuleStage::Updater)
  {
    if ((_roMod.m_sType == "UpdateGravity") || (_roMod.m_sType == "Gravity"))
    {
      return ERecognizedModuleKind::UpdateGravity;
    }
    if ((_roMod.m_sType == "UpdateDrag") || (_roMod.m_sType == "Drag"))
    {
      return ERecognizedModuleKind::UpdateDrag;
    }
  }

  return ERecognizedModuleKind::Unknown;
}

[[nodiscard]] size_t GetPayloadSizeForKind(ERecognizedModuleKind _eKind) noexcept
{
  switch (_eKind)
  {
    case ERecognizedModuleKind::Emitter:
      return AlignPayloadSize16(sizeof(SPsyEmitterDesc));
    case ERecognizedModuleKind::InitLifetime:
      return AlignPayloadSize16(sizeof(SInitLifetimeModuleDesc));
    case ERecognizedModuleKind::InitColor:
      return AlignPayloadSize16(sizeof(SInitColorModuleDesc));
    case ERecognizedModuleKind::InitSize:
      return AlignPayloadSize16(sizeof(SInitSizeModuleDesc));
    case ERecognizedModuleKind::InitVelocity:
      return AlignPayloadSize16(sizeof(SInitVelocityModuleDesc));
    case ERecognizedModuleKind::UpdateGravity:
      return AlignPayloadSize16(sizeof(SUpdateGravityModuleDesc));
    case ERecognizedModuleKind::UpdateDrag:
      return AlignPayloadSize16(sizeof(SUpdateDragModuleDesc));
    case ERecognizedModuleKind::Unknown:
    default:
      return 0u;
  }
}

void EmitAndStampBatch(
    const SPsyEmitterDesc& _roDesc,
    SEmissionContext& _roCtx,
    uint32_t _uCount,
    bool _bSubStep,
    const core::math::Vec3& _rv3EmitterStepVelWorld) noexcept
{
  if (_uCount == 0u)
  {
    return;
  }

  const SSpawnResult oSpawn =
      _roCtx.EmitBatchImmediate(_uCount, _roCtx.m_roStorage.GetActiveRibbonId());
  if ((oSpawn.m_uSpawnedCount == 0u) || oSpawn.m_oSpawnedSpans.IsEmpty())
  {
    return;
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  CPcg32& roRng = _roCtx.m_roStorage.GetRng();

  float* pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  float* pfPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  float* pfPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);

  float* pfVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  float* pfVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  float* pfVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);

  float* pfSizeX = roStore.GetFloat(EBuiltInChannel::SizeX);
  float* pfSizeY = roStore.GetFloat(EBuiltInChannel::SizeY);
  float* pfSizeZ = roStore.GetFloat(EBuiltInChannel::SizeZ);

  float* pfAge = roStore.GetFloat(EBuiltInChannel::Age);

  const uint32_t uTotalSpawned = oSpawn.m_uSpawnedCount;
  const float fInvTotal = 1.0f / static_cast<float>(uTotalSpawned);
  const float fStepDt = (IsFiniteFloat(_roCtx.m_fStepDt) && (_roCtx.m_fStepDt > 0.0f))
                            ? _roCtx.m_fStepDt
                            : 0.0f;
  const float fShapeSpeed = IsFiniteFloat(_roDesc.m_fShapeSpeed) ? _roDesc.m_fShapeSpeed : 0.0f;
  const float fInheritFactor =
      IsFiniteFloat(_roDesc.m_fInheritVelocityFactor) ? _roDesc.m_fInheritVelocityFactor : 0.0f;

  const EParentScalePolicy eScalePolicy = _roDesc.m_eParentScalePolicy;
  const ESimulationSpace eSimSpace = _roCtx.m_eEffectiveSimSpace;
  const bool bScaleShape = (eScalePolicy != EParentScalePolicy::None);
  const bool bScaleSize =
      (eScalePolicy == EParentScalePolicy::ShapeAndSize) ||
      (eScalePolicy == EParentScalePolicy::All);
  const bool bScaleVel = (eScalePolicy == EParentScalePolicy::All);

  // Precompute current transform decomposition for non-sub-stepped path.
  const core::math::Mat4 m4CurrNoScale = RemoveTransformScale(_roCtx.m_rm4CurrWorldTransform);
  const core::math::Vec3 v3CurrScale = ExtractTransformScale(_roCtx.m_rm4CurrWorldTransform);

  uint32_t uParticleOrdinal = 0u;
  const uint32_t uSpanLimit =
      (oSpawn.m_oSpawnedSpans.m_uSpanCount <= SActiveSpans::kMaxSpans)
          ? oSpawn.m_oSpawnedSpans.m_uSpanCount
          : SActiveSpans::kMaxSpans;

  for (uint32_t uSpanIdx = 0u; uSpanIdx < uSpanLimit; ++uSpanIdx)
  {
    const SSpanRange& roSpan = oSpawn.m_oSpawnedSpans.m_aoSpans[uSpanIdx];
    for (uint32_t uLocal = 0u; uLocal < roSpan.m_uCount; ++uLocal)
    {
      const uint32_t uSlot = roSpan.m_uOffset + uLocal;
      const SEmitterShapeSample oSample = SampleEmitterShape(_roDesc.m_oShape, roRng);

      core::math::Mat4 m4StepTransform = _roCtx.m_rm4CurrWorldTransform;
      core::math::Mat4 m4StepNoScale = m4CurrNoScale;
      core::math::Vec3 v3StepScale = v3CurrScale;

      if (_bSubStep)
      {
        const float fAlpha = (static_cast<float>(uParticleOrdinal) + 0.5f) * fInvTotal;
        m4StepTransform = InterpolateTransform(
            _roCtx.m_rm4PrevWorldTransform,
            _roCtx.m_rm4CurrWorldTransform,
            fAlpha);
        m4StepNoScale = RemoveTransformScale(m4StepTransform);
        v3StepScale = ExtractTransformScale(m4StepTransform);

        if (pfAge != nullptr)
        {
          pfAge[uSlot] = (1.0f - fAlpha) * fStepDt;
        }
      }

      // Position
      core::math::Vec3 v3FinalPos = oSample.m_v3LocalPosition;
      if (eSimSpace == ESimulationSpace::World)
      {
        v3FinalPos = bScaleShape
                         ? m4StepTransform.TransformPoint(oSample.m_v3LocalPosition)
                         : m4StepNoScale.TransformPoint(oSample.m_v3LocalPosition);
      }
      else
      {
        if (bScaleShape)
        {
          v3FinalPos = oSample.m_v3LocalPosition * v3StepScale;
        }
      }

      if (pfPosX != nullptr)
      {
        pfPosX[uSlot] = v3FinalPos.m_fX;
      }
      if (pfPosY != nullptr)
      {
        pfPosY[uSlot] = v3FinalPos.m_fY;
      }
      if (pfPosZ != nullptr)
      {
        pfPosZ[uSlot] = v3FinalPos.m_fZ;
      }

      // Size scaling from parent transform policy
      if (bScaleSize)
      {
        if (pfSizeX != nullptr)
        {
          pfSizeX[uSlot] *= v3StepScale.m_fX;
        }
        if (pfSizeY != nullptr)
        {
          pfSizeY[uSlot] *= v3StepScale.m_fY;
        }
        if (pfSizeZ != nullptr)
        {
          pfSizeZ[uSlot] *= v3StepScale.m_fZ;
        }
      }

      // Velocity: existing (from Initializers) + shape speed + inherited emitter velocity
      if ((pfVelX != nullptr) || (pfVelY != nullptr) || (pfVelZ != nullptr))
      {
        core::math::Vec3 v3Vel(
            (pfVelX != nullptr) ? pfVelX[uSlot] : 0.0f,
            (pfVelY != nullptr) ? pfVelY[uSlot] : 0.0f,
            (pfVelZ != nullptr) ? pfVelZ[uSlot] : 0.0f);

        const core::math::Vec3 v3ShapeVelLocal = oSample.m_v3LocalDirection * fShapeSpeed;

        if (eSimSpace == ESimulationSpace::World)
        {
          if (bScaleVel)
          {
            const core::math::Vec3 v3ExistingLocal = RotateByOrthonormalInverse(m4StepNoScale, v3Vel);
            v3Vel = m4StepNoScale.TransformDirection(v3ExistingLocal * v3StepScale);
            v3Vel += m4StepTransform.TransformDirection(v3ShapeVelLocal);
          }
          else
          {
            v3Vel += m4StepNoScale.TransformDirection(v3ShapeVelLocal);
          }

          if (fInheritFactor != 0.0f)
          {
            v3Vel += _rv3EmitterStepVelWorld * fInheritFactor;
          }
        }
        else
        {
          if (bScaleVel)
          {
            v3Vel = (v3Vel + v3ShapeVelLocal) * v3StepScale;
          }
          else
          {
            v3Vel += v3ShapeVelLocal;
          }

          if (fInheritFactor != 0.0f)
          {
            const core::math::Vec3 v3InheritLocal =
                RotateByOrthonormalInverse(m4StepNoScale, _rv3EmitterStepVelWorld);
            v3Vel += v3InheritLocal * fInheritFactor;
          }
        }

        if (pfVelX != nullptr)
        {
          pfVelX[uSlot] = v3Vel.m_fX;
        }
        if (pfVelY != nullptr)
        {
          pfVelY[uSlot] = v3Vel.m_fY;
        }
        if (pfVelZ != nullptr)
        {
          pfVelZ[uSlot] = v3Vel.m_fZ;
        }
      }

      ++uParticleOrdinal;
    }
  }
}

} // namespace

SEmitterShapeSample SampleEmitterShape(
    const SEmitterShapeDesc& _roShape,
    CPcg32& _roRng) noexcept
{
  SEmitterShapeSample oOut{};
  const core::math::Vec3 v3Offset = SanitizeVec3(_roShape.m_v3LocalOffset);
  const float fSurfaceRatio =
      IsFiniteFloat(_roShape.m_fSurfaceRatio)
          ? core::math::Clamp(_roShape.m_fSurfaceRatio, 0.0f, 1.0f)
          : 0.0f;

  switch (_roShape.m_eType)
  {
    case EEmitterShapeType::Point:
    {
      oOut.m_v3LocalPosition = v3Offset;
      oOut.m_v3LocalDirection = core::math::Vec3::UnitY();
      return oOut;
    }

    case EEmitterShapeType::Sphere:
    {
      const float fRadius = SanitizeNonNegative(_roShape.m_fRadius, 0.0f);
      const float fZ = _roRng.NextFloatBipolar();
      const float fPhi = _roRng.NextFloat01() * core::math::kTwoPi;
      const float fSinTheta = std::sqrt((1.0f - (fZ * fZ) > 0.0f) ? (1.0f - (fZ * fZ)) : 0.0f);
      const core::math::Vec3 v3Dir(
          fSinTheta * std::cos(fPhi),
          fZ,
          fSinTheta * std::sin(fPhi));

      float fR = fRadius;
      if (fSurfaceRatio < 1.0f)
      {
        const float fInnerCubed = fSurfaceRatio * fSurfaceRatio * fSurfaceRatio;
        const float fU = _roRng.NextFloat01();
        fR = fRadius * std::cbrt(fInnerCubed + ((1.0f - fInnerCubed) * fU));
      }

      oOut.m_v3LocalPosition = v3Offset + (v3Dir * fR);
      oOut.m_v3LocalDirection = v3Dir;
      return oOut;
    }

    case EEmitterShapeType::Box:
    {
      const core::math::Vec3 v3Half(
          SanitizeNonNegative(_roShape.m_v3BoxHalfExtents.m_fX, 0.0f),
          SanitizeNonNegative(_roShape.m_v3BoxHalfExtents.m_fY, 0.0f),
          SanitizeNonNegative(_roShape.m_v3BoxHalfExtents.m_fZ, 0.0f));

      if (fSurfaceRatio >= 1.0f)
      {
        core::math::Vec3 v3Normal = core::math::Vec3::UnitY();
        const core::math::Vec3 v3Surf = SampleBoxSurfacePoint(v3Half, _roRng, v3Normal);
        oOut.m_v3LocalPosition = v3Offset + v3Surf;
        oOut.m_v3LocalDirection = v3Normal;
        return oOut;
      }

      if (fSurfaceRatio <= 0.0f)
      {
        const core::math::Vec3 v3Local(
            _roRng.NextFloatBipolar() * v3Half.m_fX,
            _roRng.NextFloatBipolar() * v3Half.m_fY,
            _roRng.NextFloatBipolar() * v3Half.m_fZ);
        const float fLenSq = v3Local.LengthSquared();
        oOut.m_v3LocalPosition = v3Offset + v3Local;
        oOut.m_v3LocalDirection =
            (fLenSq > 1.0e-12f) ? (v3Local * (1.0f / std::sqrt(fLenSq))) : core::math::Vec3::UnitY();
        return oOut;
      }

      core::math::Vec3 v3Normal = core::math::Vec3::UnitY();
      const core::math::Vec3 v3Surf = SampleBoxSurfacePoint(v3Half, _roRng, v3Normal);
      const float fInnerCubed = fSurfaceRatio * fSurfaceRatio * fSurfaceRatio;
      const float fScale = std::cbrt(fInnerCubed + ((1.0f - fInnerCubed) * _roRng.NextFloat01()));
      oOut.m_v3LocalPosition = v3Offset + (v3Surf * fScale);
      oOut.m_v3LocalDirection = v3Normal;
      return oOut;
    }

    case EEmitterShapeType::Cone:
    {
      const float fBaseRadius = SanitizeNonNegative(_roShape.m_fRadius, 0.0f);
      const float fLength = SanitizeNonNegative(_roShape.m_fConeLength, 0.0f);
      const float fMaxAngle = core::math::kHalfPi - 1.0e-4f;
      const float fAngle =
          IsFiniteFloat(_roShape.m_fConeAngleRad)
              ? core::math::Clamp(_roShape.m_fConeAngleRad, 0.0f, fMaxAngle)
              : 0.0f;
      const float fTanAngle = std::tan(fAngle);
      const float fTopRadius = fBaseRadius + (fLength * fTanAngle);

      float fY = 0.0f;
      float fSliceRadius = fBaseRadius;

      if (fLength > 0.0f)
      {
        const float fUy = _roRng.NextFloat01();
        if (std::fabs(fTopRadius - fBaseRadius) > 1.0e-5f)
        {
          if (fSurfaceRatio >= 1.0f)
          {
            // Lateral frustum surface area is proportional to R(y)^2 - r0^2.
            const float fR0Sq = fBaseRadius * fBaseRadius;
            const float fR1Sq = fTopRadius * fTopRadius;
            fSliceRadius = std::sqrt(fR0Sq + ((fR1Sq - fR0Sq) * fUy));
          }
          else
          {
            // Frustum volume is proportional to R(y)^3 - r0^3.
            const float fR0Cubed = fBaseRadius * fBaseRadius * fBaseRadius;
            const float fR1Cubed = fTopRadius * fTopRadius * fTopRadius;
            fSliceRadius = std::cbrt(fR0Cubed + ((fR1Cubed - fR0Cubed) * fUy));
          }
          fY = core::math::Clamp((fSliceRadius - fBaseRadius) / fTanAngle, 0.0f, fLength);
        }
        else
        {
          fY = fUy * fLength;
          fSliceRadius = fBaseRadius;
        }
      }

      const float fPhi = _roRng.NextFloat01() * core::math::kTwoPi;
      float fRadial = fSliceRadius;
      if (fSurfaceRatio < 1.0f)
      {
        const float fInnerSq = fSurfaceRatio * fSurfaceRatio;
        fRadial = fSliceRadius * std::sqrt(fInnerSq + ((1.0f - fInnerSq) * _roRng.NextFloat01()));
      }

      const float fCosPhi = std::cos(fPhi);
      const float fSinPhi = std::sin(fPhi);

      const core::math::Vec3 v3Local(fRadial * fCosPhi, fY, fRadial * fSinPhi);
      const float fRadialFrac = (fSliceRadius > 1.0e-6f) ? (fRadial / fSliceRadius) : 0.0f;
      const float fSlope = fRadialFrac * fTanAngle;
      const float fInvNorm = 1.0f / std::sqrt(1.0f + (fSlope * fSlope));
      const core::math::Vec3 v3Dir(
          (fSlope * fCosPhi) * fInvNorm,
          fInvNorm,
          (fSlope * fSinPhi) * fInvNorm);

      oOut.m_v3LocalPosition = v3Offset + v3Local;
      oOut.m_v3LocalDirection = v3Dir;
      return oOut;
    }

    case EEmitterShapeType::Ring:
    {
      const float fROut = SanitizeNonNegative(_roShape.m_fRadius, 0.0f);
      const float fRInRaw = SanitizeNonNegative(_roShape.m_fInnerRadius, 0.0f);
      const float fRIn = (fRInRaw < fROut) ? fRInRaw : fROut;
      const float fEffIn = fRIn + ((fROut - fRIn) * fSurfaceRatio);

      const float fPhi = _roRng.NextFloat01() * core::math::kTwoPi;
      float fR = fROut;
      if ((fSurfaceRatio < 1.0f) && (fEffIn < fROut))
      {
        const float fInSq = fEffIn * fEffIn;
        const float fOutSq = fROut * fROut;
        fR = std::sqrt(fInSq + ((fOutSq - fInSq) * _roRng.NextFloat01()));
      }

      const core::math::Vec3 v3Radial(std::cos(fPhi), 0.0f, std::sin(fPhi));
      oOut.m_v3LocalPosition = v3Offset + (v3Radial * fR);
      oOut.m_v3LocalDirection = v3Radial;
      return oOut;
    }

    default:
    {
      oOut.m_v3LocalPosition = v3Offset;
      oOut.m_v3LocalDirection = core::math::Vec3::UnitY();
      return oOut;
    }
  }
}

core::math::Vec3 ExtractTransformScale(const core::math::Mat4& _rm4Transform) noexcept
{
  const core::math::Vec3 v3Col0(_rm4Transform[0u].m_fX, _rm4Transform[0u].m_fY, _rm4Transform[0u].m_fZ);
  const core::math::Vec3 v3Col1(_rm4Transform[1u].m_fX, _rm4Transform[1u].m_fY, _rm4Transform[1u].m_fZ);
  const core::math::Vec3 v3Col2(_rm4Transform[2u].m_fX, _rm4Transform[2u].m_fY, _rm4Transform[2u].m_fZ);

  const float fSx = v3Col0.Length();
  const float fSy = v3Col1.Length();
  const float fSz = v3Col2.Length();

  return core::math::Vec3(
      IsFiniteFloat(fSx) ? fSx : 1.0f,
      IsFiniteFloat(fSy) ? fSy : 1.0f,
      IsFiniteFloat(fSz) ? fSz : 1.0f);
}

core::math::Mat4 RemoveTransformScale(const core::math::Mat4& _rm4Transform) noexcept
{
  core::math::Vec3 v3X(_rm4Transform[0u].m_fX, _rm4Transform[0u].m_fY, _rm4Transform[0u].m_fZ);
  core::math::Vec3 v3Y(_rm4Transform[1u].m_fX, _rm4Transform[1u].m_fY, _rm4Transform[1u].m_fZ);
  core::math::Vec3 v3Z(_rm4Transform[2u].m_fX, _rm4Transform[2u].m_fY, _rm4Transform[2u].m_fZ);

  const float fLenX = v3X.Length();
  const float fLenY = v3Y.Length();
  const float fLenZ = v3Z.Length();

  const bool bValidX = IsFiniteFloat(fLenX) && (fLenX > core::math::kNormalizeEpsilon);
  const bool bValidY = IsFiniteFloat(fLenY) && (fLenY > core::math::kNormalizeEpsilon);
  const bool bValidZ = IsFiniteFloat(fLenZ) && (fLenZ > core::math::kNormalizeEpsilon);

  if (bValidX)
  {
    v3X = v3X * (1.0f / fLenX);
  }
  if (bValidY)
  {
    v3Y = v3Y * (1.0f / fLenY);
  }
  if (bValidZ)
  {
    v3Z = v3Z * (1.0f / fLenZ);
  }

  if (!bValidX || !bValidY || !bValidZ)
  {
    if (!bValidX && !bValidY && !bValidZ)
    {
      v3X = core::math::Vec3::UnitX();
      v3Y = core::math::Vec3::UnitY();
      v3Z = core::math::Vec3::UnitZ();
    }
    else if (bValidX && bValidY)
    {
      v3Z = core::math::Cross(v3X, v3Y).Normalize();
      if (v3Z.LengthSquared() <= 1.0e-8f)
      {
        v3X = core::math::Vec3::UnitX();
        v3Y = core::math::Vec3::UnitY();
        v3Z = core::math::Vec3::UnitZ();
      }
    }
    else if (bValidY && bValidZ)
    {
      v3X = core::math::Cross(v3Y, v3Z).Normalize();
      if (v3X.LengthSquared() <= 1.0e-8f)
      {
        v3X = core::math::Vec3::UnitX();
        v3Y = core::math::Vec3::UnitY();
        v3Z = core::math::Vec3::UnitZ();
      }
    }
    else if (bValidZ && bValidX)
    {
      v3Y = core::math::Cross(v3Z, v3X).Normalize();
      if (v3Y.LengthSquared() <= 1.0e-8f)
      {
        v3X = core::math::Vec3::UnitX();
        v3Y = core::math::Vec3::UnitY();
        v3Z = core::math::Vec3::UnitZ();
      }
    }
    else
    {
      v3X = core::math::Vec3::UnitX();
      v3Y = core::math::Vec3::UnitY();
      v3Z = core::math::Vec3::UnitZ();
    }
  }

  const core::math::Vec3 v3Trans = SanitizeVec3(
      core::math::Vec3(_rm4Transform[3u].m_fX, _rm4Transform[3u].m_fY, _rm4Transform[3u].m_fZ));

  return core::math::Mat4(
      core::math::Vec4(v3X, 0.0f),
      core::math::Vec4(v3Y, 0.0f),
      core::math::Vec4(v3Z, 0.0f),
      core::math::Vec4(v3Trans, 1.0f));
}

core::math::Mat4 InterpolateTransform(
    const core::math::Mat4& _rm4Prev,
    const core::math::Mat4& _rm4Curr,
    float _fAlpha) noexcept
{
  const float fT = IsFiniteFloat(_fAlpha) ? core::math::Clamp(_fAlpha, 0.0f, 1.0f) : 0.0f;
  if (fT <= 0.0f)
  {
    return _rm4Prev;
  }
  if (fT >= 1.0f)
  {
    return _rm4Curr;
  }

  const core::math::Vec3 v3PrevPos(_rm4Prev[3u].m_fX, _rm4Prev[3u].m_fY, _rm4Prev[3u].m_fZ);
  const core::math::Vec3 v3CurrPos(_rm4Curr[3u].m_fX, _rm4Curr[3u].m_fY, _rm4Curr[3u].m_fZ);
  const core::math::Vec3 v3Pos = v3PrevPos + ((v3CurrPos - v3PrevPos) * fT);

  const core::math::Vec3 v3PrevScale = ExtractTransformScale(_rm4Prev);
  const core::math::Vec3 v3CurrScale = ExtractTransformScale(_rm4Curr);
  const core::math::Vec3 v3Scale = v3PrevScale + ((v3CurrScale - v3PrevScale) * fT);

  const core::math::Quat qPrev = core::math::Quat::FromMat4(RemoveTransformScale(_rm4Prev)).Normalize();
  core::math::Quat qCurr = core::math::Quat::FromMat4(RemoveTransformScale(_rm4Curr)).Normalize();
  if (core::math::Dot(qPrev, qCurr) < 0.0f)
  {
    qCurr = -qCurr;
  }
  const core::math::Quat qRot = core::math::Slerp(qPrev, qCurr, fT).Normalize();

  return core::math::Mat4::TRS(v3Pos, qRot, v3Scale);
}

core::math::Vec3 ComputeEmitterStepVelocity(
    const core::math::Mat4& _rm4Prev,
    const core::math::Mat4& _rm4Curr,
    float _fStepDt) noexcept
{
  if (!IsFiniteFloat(_fStepDt) || !(_fStepDt > kMinSafeParticleLifetime))
  {
    return core::math::Vec3::Zero();
  }

  const core::math::Vec3 v3Prev(_rm4Prev[3u].m_fX, _rm4Prev[3u].m_fY, _rm4Prev[3u].m_fZ);
  const core::math::Vec3 v3Curr(_rm4Curr[3u].m_fX, _rm4Curr[3u].m_fY, _rm4Curr[3u].m_fZ);
  const core::math::Vec3 v3Vel = (v3Curr - v3Prev) * (1.0f / _fStepDt);
  return SanitizeVec3(v3Vel);
}

uint32_t EvaluateScheduledBursts(
    const SPsyBurstDesc* _pBursts,
    uint32_t _uBurstCount,
    float _fPrevSetAge,
    float _fCurrSetAge,
    uint32_t _uSetLoopCount,
    SPsyBurstRuntimeState& _roBurstState) noexcept
{
  (void)_fPrevSetAge;

  if (_roBurstState.m_uLastObservedLoopCount != _uSetLoopCount)
  {
    _roBurstState.Reset();
    _roBurstState.m_uLastObservedLoopCount = _uSetLoopCount;
  }

  if ((_pBursts == nullptr) || (_uBurstCount == 0u) || !IsFiniteFloat(_fCurrSetAge))
  {
    return 0u;
  }

  const uint32_t uClampedCount =
      (_uBurstCount <= kMaxBurstsPerEmitter) ? _uBurstCount : kMaxBurstsPerEmitter;

  uint32_t uTotalEmit = 0u;
  constexpr float kTimeEpsilon = 1.0e-6f;

  for (uint32_t uIdx = 0u; uIdx < uClampedCount; ++uIdx)
  {
    const SPsyBurstDesc& roBurst = _pBursts[uIdx];
    if ((roBurst.m_uCount == 0u) || !IsFiniteFloat(roBurst.m_fTime) || (roBurst.m_fTime < 0.0f))
    {
      continue;
    }

    uint32_t uFired = _roBurstState.m_auCyclesFired[uIdx];
    if ((roBurst.m_uCycles != 0u) && (uFired >= roBurst.m_uCycles))
    {
      continue;
    }

    const float fInterval =
        (IsFiniteFloat(roBurst.m_fInterval) && (roBurst.m_fInterval > 0.0f))
            ? roBurst.m_fInterval
            : 0.0f;

    while ((roBurst.m_uCycles == 0u) || (uFired < roBurst.m_uCycles))
    {
      const float fTriggerTime = roBurst.m_fTime + (static_cast<float>(uFired) * fInterval);
      if (fTriggerTime > (_fCurrSetAge + kTimeEpsilon))
      {
        break;
      }

      uTotalEmit += roBurst.m_uCount;
      ++uFired;

      if ((roBurst.m_uCycles == 0u) && (fInterval <= 0.0f))
      {
        break;
      }
    }

    _roBurstState.m_auCyclesFired[uIdx] = uFired;
  }

  return uTotalEmit;
}

void ExecutePsyEmitter(
    const void* _pEmitterPayload,
    SEmissionContext& _roCtx) noexcept
{
  if (_pEmitterPayload == nullptr)
  {
    return;
  }

  const auto& roDesc = *static_cast<const SPsyEmitterDesc*>(_pEmitterPayload);

  // 1. Continuous spawn rate into persistent per-set fractional accumulator.
  uint32_t uContinuousCount = 0u;
  float fRateScale =
      _roCtx.m_roStorage.GetStore().GetUniformFloat(ToChannelId(EBuiltInChannel::SetSpawnRateScale), 1.0f);
  if (!IsFiniteFloat(fRateScale) || (fRateScale < 0.0f))
  {
    fRateScale = 0.0f;
  }

  if (IsFiniteFloat(roDesc.m_fSpawnRate) &&
      (roDesc.m_fSpawnRate > 0.0f) &&
      IsFiniteFloat(_roCtx.m_fStepDt) &&
      (_roCtx.m_fStepDt > 0.0f))
  {
    _roCtx.m_rfSpawnAccumulator += roDesc.m_fSpawnRate * fRateScale * _roCtx.m_fStepDt;
    if (IsFiniteFloat(_roCtx.m_rfSpawnAccumulator) && (_roCtx.m_rfSpawnAccumulator >= 1.0f))
    {
      uContinuousCount = static_cast<uint32_t>(_roCtx.m_rfSpawnAccumulator);
      _roCtx.m_rfSpawnAccumulator -= static_cast<float>(uContinuousCount);
    }
  }

  // 2. Scheduled bursts (zero heap allocations).
  uint32_t uBurstCount = 0u;
  if ((roDesc.m_uBurstCount > 0u) && (_roCtx.m_pBurstState != nullptr))
  {
    uBurstCount = EvaluateScheduledBursts(
        roDesc.m_aoBursts,
        roDesc.m_uBurstCount,
        _roCtx.m_fPrevSetAge,
        _roCtx.m_fCurrSetAge,
        _roCtx.m_uSetLoopCount,
        *_roCtx.m_pBurstState);
  }

  if ((uContinuousCount == 0u) && (uBurstCount == 0u))
  {
    return;
  }

  const core::math::Vec3 v3EmitterStepVelWorld = ComputeEmitterStepVelocity(
      _roCtx.m_rm4PrevWorldTransform,
      _roCtx.m_rm4CurrWorldTransform,
      _roCtx.m_fStepDt);

  if (uContinuousCount > 0u)
  {
    EmitAndStampBatch(roDesc, _roCtx, uContinuousCount, roDesc.m_bSubStepping, v3EmitterStepVelWorld);
  }

  if (uBurstCount > 0u)
  {
    EmitAndStampBatch(roDesc, _roCtx, uBurstCount, roDesc.m_bSubStepBursts, v3EmitterStepVelWorld);
  }
}

bool BindDeclarativeModules(CParticleSystemAsset& _roAsset) noexcept
{
  const uint32_t uSetCount = _roAsset.GetSetCount();

  // Pass 1: Compute exact total 16B-aligned payload budget for a single pointer-stable reservation.
  size_t uTotalPayloadBytes = 0u;
  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const SParticleSetAssetDesc* pSet = _roAsset.GetSet(uSetIdx);
    if (pSet == nullptr)
    {
      continue;
    }

    for (const SPsyModuleDesc& roMod : pSet->m_vctDeclarativeModules)
    {
      const size_t uBaseBytes = GetPayloadSizeForKind(ClassifyDeclarativeModule(roMod));
      if (uBaseBytes > 0u)
      {
        uTotalPayloadBytes += uBaseBytes;
      }
      else if (const size_t uRenderBytes = EstimatePsyRenderModulePayloadBytes(roMod); uRenderBytes > 0u)
      {
        uTotalPayloadBytes += uRenderBytes;
      }
      else
      {
        uTotalPayloadBytes += detail::EstimateSamplerModulePayloadBytes(roMod) +
                              detail::EstimateExpressionModulePayloadBytes(roMod);
      }
    }

    uTotalPayloadBytes += pSet->m_vctEventHandlers.size() * sizeof(SPsyEventHandlerDesc);
  }

  if (uTotalPayloadBytes == 0u)
  {
    return BindSubEmitterHandlers(_roAsset);
  }

  _roAsset.ClearCompiledPayloads();
  _roAsset.ReserveCompiledPayloadBytes(uTotalPayloadBytes);

  // Pass 2: Compile recognized modules and append bindings to each set.
  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    SParticleSetAssetDesc* pSet = _roAsset.GetMutableSet(uSetIdx);
    if ((pSet == nullptr) || pSet->m_vctDeclarativeModules.empty())
    {
      continue;
    }

    pSet->m_vctEmitters.clear();
    pSet->m_vctInitializers.clear();
    pSet->m_vctUpdaters.clear();

    for (uint32_t uModIdx = 0u; uModIdx < pSet->m_vctDeclarativeModules.size(); ++uModIdx)
    {
      const SPsyModuleDesc& roMod = pSet->m_vctDeclarativeModules[uModIdx];
      const ERecognizedModuleKind eKind = ClassifyDeclarativeModule(roMod);
      switch (eKind)
      {
        case ERecognizedModuleKind::Emitter:
        {
          SPsyEmitterDesc oDesc{};

          if (const SPsyModuleParam* p = FindModuleParam(roMod, "spawnRate"))
          {
            oDesc.m_fSpawnRate = SanitizeNonNegative(p->m_v4Value.m_fX);
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "shapeSpeed"))
          {
            oDesc.m_fShapeSpeed = p->m_v4Value.m_fX;
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "inheritVelocityFactor"))
          {
            oDesc.m_fInheritVelocityFactor = p->m_v4Value.m_fX;
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "shapeType"))
          {
            const uint32_t uType = static_cast<uint32_t>(SanitizeNonNegative(p->m_v4Value.m_fX));
            if (uType <= static_cast<uint32_t>(EEmitterShapeType::Ring))
            {
              oDesc.m_oShape.m_eType = static_cast<EEmitterShapeType>(uType);
            }
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "radius"))
          {
            oDesc.m_oShape.m_fRadius = SanitizeNonNegative(p->m_v4Value.m_fX);
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "innerRadius"))
          {
            oDesc.m_oShape.m_fInnerRadius = SanitizeNonNegative(p->m_v4Value.m_fX);
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "surfaceRatio"))
          {
            oDesc.m_oShape.m_fSurfaceRatio = core::math::Clamp(p->m_v4Value.m_fX, 0.0f, 1.0f);
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "coneAngleRad"))
          {
            oDesc.m_oShape.m_fConeAngleRad = SanitizeNonNegative(p->m_v4Value.m_fX);
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "coneLength"))
          {
            oDesc.m_oShape.m_fConeLength = SanitizeNonNegative(p->m_v4Value.m_fX);
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "boxHalfExtents"))
          {
            oDesc.m_oShape.m_v3BoxHalfExtents = ParamToVec3(*p);
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "localOffset"))
          {
            oDesc.m_oShape.m_v3LocalOffset = ParamToVec3(*p);
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "parentScalePolicy"))
          {
            const uint32_t uPol = static_cast<uint32_t>(SanitizeNonNegative(p->m_v4Value.m_fX));
            if (uPol <= static_cast<uint32_t>(EParentScalePolicy::All))
            {
              oDesc.m_eParentScalePolicy = static_cast<EParentScalePolicy>(uPol);
            }
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "subStepping"))
          {
            oDesc.m_bSubStepping = (p->m_v4Value.m_fX != 0.0f);
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "subStepBursts"))
          {
            oDesc.m_bSubStepBursts = (p->m_v4Value.m_fX != 0.0f);
          }
          if (const SPsyModuleParam* p = FindModuleParam(roMod, "burst"))
          {
            SPsyBurstDesc oBurst{};
            oBurst.m_fTime = SanitizeNonNegative(p->m_v4Value.m_fX);
            oBurst.m_uCount =
                (p->m_uComponentCount >= 2u) ? static_cast<uint32_t>(SanitizeNonNegative(p->m_v4Value.m_fY)) : 0u;
            oBurst.m_uCycles =
                (p->m_uComponentCount >= 3u) ? static_cast<uint32_t>(SanitizeNonNegative(p->m_v4Value.m_fZ)) : 1u;
            oBurst.m_fInterval =
                (p->m_uComponentCount >= 4u) ? SanitizeNonNegative(p->m_v4Value.m_fW) : 0.0f;
            (void)oDesc.AddBurst(oBurst);
          }

          const SPsyEmitterDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
          if (pCompiled == nullptr)
          {
            return false;
          }
          pSet->m_vctEmitters.push_back(MakePsyEmitterBinding(pCompiled));
          break;
        }

        case ERecognizedModuleKind::InitLifetime:
        {
          SInitLifetimeModuleDesc oDesc{};
          const SPsyModuleParam* pMin = FindModuleParam(roMod, "min");
          const SPsyModuleParam* pMax = FindModuleParam(roMod, "max");
          if ((pMin != nullptr) && (pMax != nullptr))
          {
            oDesc.m_oLifetime = SSamplerFloatDesc::MakeUniformRandom(pMin->m_v4Value.m_fX, pMax->m_v4Value.m_fX);
          }
          else if (const SPsyModuleParam* pVal = FindModuleParam(roMod, "value"))
          {
            oDesc.m_oLifetime = SSamplerFloatDesc::MakeConstant(pVal->m_v4Value.m_fX);
          }
          else if (const SPsyModuleParam* pLife = FindModuleParam(roMod, "lifetime"))
          {
            oDesc.m_oLifetime = SSamplerFloatDesc::MakeConstant(pLife->m_v4Value.m_fX);
          }

          if (const SPsyModuleParam* pMinLife = FindModuleParam(roMod, "minLifetime"))
          {
            oDesc.m_fMinLifetime = pMinLife->m_v4Value.m_fX;
          }

          const SInitLifetimeModuleDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
          if (pCompiled == nullptr)
          {
            return false;
          }
          pSet->m_vctInitializers.push_back(MakeInitLifetimeBinding(pCompiled));
          break;
        }

        case ERecognizedModuleKind::InitColor:
        {
          SInitColorModuleDesc oDesc{};
          bool bUniform = false;
          if (const SPsyModuleParam* pUni = FindModuleParam(roMod, "uniform"))
          {
            bUniform = (pUni->m_v4Value.m_fX != 0.0f);
          }

          const SPsyModuleParam* pMin = FindModuleParam(roMod, "min");
          const SPsyModuleParam* pMax = FindModuleParam(roMod, "max");
          if ((pMin != nullptr) && (pMax != nullptr))
          {
            oDesc.m_oColor = SSamplerVec4Desc::MakeUniformRandom(pMin->m_v4Value, pMax->m_v4Value, bUniform);
          }
          else if (const SPsyModuleParam* pVal = FindModuleParam(roMod, "value"))
          {
            oDesc.m_oColor = SSamplerVec4Desc::MakeConstant(pVal->m_v4Value);
          }
          else if (const SPsyModuleParam* pCol = FindModuleParam(roMod, "color"))
          {
            oDesc.m_oColor = SSamplerVec4Desc::MakeConstant(pCol->m_v4Value);
          }

          const SInitColorModuleDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
          if (pCompiled == nullptr)
          {
            return false;
          }
          pSet->m_vctInitializers.push_back(MakeInitColorBinding(pCompiled));
          break;
        }

        case ERecognizedModuleKind::InitSize:
        {
          SInitSizeModuleDesc oDesc{};
          bool bUniform = false;
          if (const SPsyModuleParam* pUni = FindModuleParam(roMod, "uniform"))
          {
            bUniform = (pUni->m_v4Value.m_fX != 0.0f);
          }
          if (const SPsyModuleParam* pMul = FindModuleParam(roMod, "multiply"))
          {
            oDesc.m_bMultiplyExisting = (pMul->m_v4Value.m_fX != 0.0f);
          }

          const SPsyModuleParam* pMin = FindModuleParam(roMod, "min");
          const SPsyModuleParam* pMax = FindModuleParam(roMod, "max");
          if ((pMin != nullptr) && (pMax != nullptr))
          {
            oDesc.m_oSize = SSamplerVec3Desc::MakeUniformRandom(
                ParamToVec3(*pMin),
                ParamToVec3(*pMax),
                bUniform);
          }
          else if (const SPsyModuleParam* pVal = FindModuleParam(roMod, "value"))
          {
            oDesc.m_oSize = SSamplerVec3Desc::MakeConstant(ParamToVec3(*pVal));
          }
          else if (const SPsyModuleParam* pSz = FindModuleParam(roMod, "size"))
          {
            oDesc.m_oSize = SSamplerVec3Desc::MakeConstant(ParamToVec3(*pSz));
          }

          const SInitSizeModuleDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
          if (pCompiled == nullptr)
          {
            return false;
          }
          pSet->m_vctInitializers.push_back(MakeInitSizeBinding(pCompiled));
          break;
        }

        case ERecognizedModuleKind::InitVelocity:
        {
          SInitVelocityModuleDesc oDesc{};
          bool bUniform = false;
          if (const SPsyModuleParam* pUni = FindModuleParam(roMod, "uniform"))
          {
            bUniform = (pUni->m_v4Value.m_fX != 0.0f);
          }
          if (const SPsyModuleParam* pAdd = FindModuleParam(roMod, "additive"))
          {
            oDesc.m_bAdditive = (pAdd->m_v4Value.m_fX != 0.0f);
          }
          if (const SPsyModuleParam* pSpace = FindModuleParam(roMod, "space"))
          {
            oDesc.m_eVelocitySpace =
                (pSpace->m_v4Value.m_fX != 0.0f) ? ESimulationSpace::World : ESimulationSpace::Local;
          }

          const SPsyModuleParam* pMin = FindModuleParam(roMod, "min");
          const SPsyModuleParam* pMax = FindModuleParam(roMod, "max");
          if ((pMin != nullptr) && (pMax != nullptr))
          {
            oDesc.m_oVelocity = SSamplerVec3Desc::MakeUniformRandom(
                ParamToVec3(*pMin),
                ParamToVec3(*pMax),
                bUniform);
          }
          else if (const SPsyModuleParam* pVal = FindModuleParam(roMod, "value"))
          {
            oDesc.m_oVelocity = SSamplerVec3Desc::MakeConstant(ParamToVec3(*pVal));
          }
          else if (const SPsyModuleParam* pVel = FindModuleParam(roMod, "velocity"))
          {
            oDesc.m_oVelocity = SSamplerVec3Desc::MakeConstant(ParamToVec3(*pVel));
          }

          const SInitVelocityModuleDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
          if (pCompiled == nullptr)
          {
            return false;
          }
          pSet->m_vctInitializers.push_back(MakeInitVelocityBinding(pCompiled));
          break;
        }

        case ERecognizedModuleKind::UpdateGravity:
        {
          SUpdateGravityModuleDesc oDesc{};
          if (const SPsyModuleParam* pGrav = FindModuleParam(roMod, "gravity"))
          {
            oDesc.m_v3Gravity = (pGrav->m_uComponentCount == 1u)
                                    ? core::math::Vec3(0.0f, pGrav->m_v4Value.m_fX, 0.0f)
                                    : ParamToVec3(*pGrav);
          }
          else if (const SPsyModuleParam* pVal = FindModuleParam(roMod, "value"))
          {
            oDesc.m_v3Gravity = (pVal->m_uComponentCount == 1u)
                                    ? core::math::Vec3(0.0f, pVal->m_v4Value.m_fX, 0.0f)
                                    : ParamToVec3(*pVal);
          }
          if (const SPsyModuleParam* pSpace = FindModuleParam(roMod, "space"))
          {
            oDesc.m_eForceSpace =
                (pSpace->m_v4Value.m_fX != 0.0f) ? ESimulationSpace::World : ESimulationSpace::Local;
          }

          const SUpdateGravityModuleDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
          if (pCompiled == nullptr)
          {
            return false;
          }
          pSet->m_vctUpdaters.push_back(MakeUpdateGravityBinding(pCompiled));
          break;
        }

        case ERecognizedModuleKind::UpdateDrag:
        {
          SUpdateDragModuleDesc oDesc{};
          if (const SPsyModuleParam* pDrag = FindModuleParam(roMod, "drag"))
          {
            oDesc.m_fDrag = SanitizeNonNegative(pDrag->m_v4Value.m_fX);
          }
          else if (const SPsyModuleParam* pVal = FindModuleParam(roMod, "value"))
          {
            oDesc.m_fDrag = SanitizeNonNegative(pVal->m_v4Value.m_fX);
          }
          if (const SPsyModuleParam* pMinSpd = FindModuleParam(roMod, "minSpeed"))
          {
            oDesc.m_fMinSpeed = SanitizeNonNegative(pMinSpd->m_v4Value.m_fX);
          }

          const SUpdateDragModuleDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
          if (pCompiled == nullptr)
          {
            return false;
          }
          pSet->m_vctUpdaters.push_back(MakeUpdateDragBinding(pCompiled));
          break;
        }

        case ERecognizedModuleKind::Unknown:
        default:
        {
          bool bRecognizedExpression = false;
          if (!detail::BindExpressionModule(
                  _roAsset,
                  *pSet,
                  static_cast<uint16_t>(uSetIdx),
                  static_cast<uint16_t>(uModIdx),
                  roMod,
                  bRecognizedExpression))
          {
            return false;
          }
          if (bRecognizedExpression)
          {
            break;
          }
          bool bRecognizedSampler = false;
          if (!detail::BindSamplerModule(_roAsset, *pSet, roMod, bRecognizedSampler))
          {
            return false;
          }
          (void)bRecognizedSampler;
          break;
        }
      }
    }
  }

  if (!BindPsyRenderModules(_roAsset))
  {
    return false;
  }

  if (!BindSubEmitterHandlers(_roAsset))
  {
    return false;
  }

  return true;
}

} // namespace psy
