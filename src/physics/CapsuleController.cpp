#include "physics/CapsuleController.h"

#include "core/math/MathCommon.h"
#include "physics/PhysicsWorld.h"

#include <algorithm>
#include <cmath>

namespace physics
{
  namespace
  {
    constexpr float kMinMoveDistance = 1.0e-5f;
    constexpr float kGroundProbeDistance = 0.06f;

    [[nodiscard]] bool IsFiniteVec3(const core::math::Vec3 &v3Value) noexcept
    {
      return std::isfinite(v3Value.m_fX) && std::isfinite(v3Value.m_fY) && std::isfinite(v3Value.m_fZ);
    }
  } // namespace

  CCapsuleCharacterController::CCapsuleCharacterController(const SCapsuleControllerConfig &rConfig) noexcept
  {
    SetConfig(rConfig);
  }

  void CCapsuleCharacterController::SetConfig(const SCapsuleControllerConfig &rConfig) noexcept
  {
    m_oConfig = rConfig;
    m_oConfig.m_fRadius = std::max(m_oConfig.m_fRadius, 0.05f);
    m_oConfig.m_fTotalHeight = std::max(m_oConfig.m_fTotalHeight, m_oConfig.m_fRadius * 2.0f);
    m_oConfig.m_fSkinWidth = std::clamp(m_oConfig.m_fSkinWidth, 0.001f, 0.1f);
    m_oConfig.m_fMaxSlopeAngleRadians = std::clamp(m_oConfig.m_fMaxSlopeAngleRadians, 0.05f, 1.50f);
    m_oConfig.m_uMaxSlideIterations = std::clamp(m_oConfig.m_uMaxSlideIterations, 1u, 8u);
  }

  void CCapsuleCharacterController::SetBasePosition(const core::math::Vec3 &v3BasePosition) noexcept
  {
    if (IsFiniteVec3(v3BasePosition))
      m_v3BasePosition = v3BasePosition;
    m_v3Velocity = core::math::Vec3::Zero();
    m_v3GroundNormal = core::math::Vec3::UnitY();
    m_v3GroundPoint = m_v3BasePosition;
    m_hGroundBody = PhysicsBodyHandle::Invalid();
    m_bGrounded = false;
  }

  SCapsule CCapsuleCharacterController::GetWorldCapsule() const noexcept
  {
    return SCapsule::FromBaseTotalHeight(m_v3BasePosition, m_oConfig.m_fTotalHeight, m_oConfig.m_fRadius);
  }

  core::math::Vec3 CCapsuleCharacterController::GetCenterPosition() const noexcept
  {
    return core::math::Vec3(m_v3BasePosition.m_fX,
                            m_v3BasePosition.m_fY + m_oConfig.m_fTotalHeight * 0.5f,
                            m_v3BasePosition.m_fZ);
  }

  bool CCapsuleCharacterController::IsWalkableNormal(const core::math::Vec3 &v3Normal) const noexcept
  {
    return v3Normal.m_fY >= std::cos(m_oConfig.m_fMaxSlopeAngleRadians);
  }

  SCapsuleMoveResult CCapsuleCharacterController::Move(const CPhysicsWorld &rWorld,
                                                       const core::math::Vec3 &v3DesiredHorizontalVel,
                                                       bool bJumpRequested,
                                                       float fDeltaTime,
                                                       const SQueryFilter &rFilter) noexcept
  {
    SCapsuleMoveResult oResult{};
    if (!std::isfinite(fDeltaTime) || fDeltaTime <= 0.0f)
    {
      oResult.m_bGrounded = m_bGrounded;
      oResult.m_v3GroundNormal = m_v3GroundNormal;
      oResult.m_v3GroundPoint = m_v3GroundPoint;
      oResult.m_hGroundBody = m_hGroundBody;
      return oResult;
    }

    const float fDt = std::min(fDeltaTime, 0.1f);
    const core::math::Vec3 v3PrevBase = m_v3BasePosition;
    const bool bWasGrounded = m_bGrounded;

    // 1. Update horizontal desired velocity and vertical gravity/jump velocity.
    core::math::Vec3 v3HorizVel(
        std::isfinite(v3DesiredHorizontalVel.m_fX) ? v3DesiredHorizontalVel.m_fX : 0.0f,
        0.0f,
        std::isfinite(v3DesiredHorizontalVel.m_fZ) ? v3DesiredHorizontalVel.m_fZ : 0.0f);

    bool bJumpedThisStep = false;
    if (bWasGrounded && bJumpRequested)
    {
      m_v3Velocity.m_fY = m_oConfig.m_fJumpSpeed;
      m_bGrounded = false;
      bJumpedThisStep = true;
    }
    else if (bWasGrounded && m_v3Velocity.m_fY < 0.0f)
    {
      m_v3Velocity.m_fY = 0.0f;
    }

    m_v3Velocity.m_fY += m_oConfig.m_fGravity * fDt;

    // 2. Horizontal collide-and-slide with walkable slope projection.
    core::math::Vec3 v3Remaining = v3HorizVel * fDt;
    const float fRequestedHorizDist = v3Remaining.Length();

    // When already grounded on a walkable slope and moving horizontally, project initial
    // displacement onto the ground plane so uphill motion starts parallel to the ramp.
    if (bWasGrounded && !bJumpedThisStep && fRequestedHorizDist > kMinMoveDistance &&
        IsWalkableNormal(m_v3GroundNormal))
    {
      const float fIntoSlope = core::math::Dot(v3Remaining, m_v3GroundNormal);
      if (fIntoSlope < 0.0f)
      {
        core::math::Vec3 v3Projected = v3Remaining - m_v3GroundNormal * fIntoSlope;
        const float fProjLen = v3Projected.Length();
        if (fProjLen > kMinMoveDistance)
          v3Remaining = v3Projected * (fRequestedHorizDist / fProjLen);
      }
    }

    for (std::uint32_t uIter = 0u; uIter < m_oConfig.m_uMaxSlideIterations; ++uIter)
    {
      const float fMoveLen = v3Remaining.Length();
      if (fMoveLen <= kMinMoveDistance)
        break;

      const core::math::Vec3 v3Dir = v3Remaining / fMoveLen;
      const SCapsuleSweep oSweep(GetWorldCapsule(), v3Dir, fMoveLen + m_oConfig.m_fSkinWidth, 0.0f);
      SSweepHit oHit{};
      ++oResult.m_uSweepCount;

      if (!rWorld.SweepCapsule(oSweep, oHit, rFilter))
      {
        m_v3BasePosition += v3Remaining;
        break;
      }

      if (oHit.IsInitialOverlap())
      {
        // Push cleanly out of initial overlap along separating normal.
        const float fPushOut = std::max(oHit.m_fPenetrationDepth, 0.0f) + m_oConfig.m_fSkinWidth;
        m_v3BasePosition += oHit.m_v3Normal * fPushOut;
        const float fInto = core::math::Dot(v3Remaining, oHit.m_v3Normal);
        if (fInto < 0.0f)
        {
          if (IsWalkableNormal(oHit.m_v3Normal))
          {
            v3Remaining -= oHit.m_v3Normal * fInto;
          }
          else
          {
            oResult.m_bHitWall = true;
            core::math::Vec3 v3WallNormal(oHit.m_v3Normal.m_fX, 0.0f, oHit.m_v3Normal.m_fZ);
            const float fWallLenSq = v3WallNormal.LengthSquared();
            if (fWallLenSq > kMinMoveDistance * kMinMoveDistance)
            {
              v3WallNormal = v3WallNormal / std::sqrt(fWallLenSq);
              v3Remaining.m_fY = 0.0f;
              const float fIntoWall = core::math::Dot(v3Remaining, v3WallNormal);
              if (fIntoWall < 0.0f)
                v3Remaining -= v3WallNormal * fIntoWall;
            }
          }
        }
        continue;
      }

      const float fCosInto = std::max(0.25f, -core::math::Dot(v3Dir, oHit.m_v3Normal));
      const float fSafeTravel = std::max(0.0f, oHit.m_fDistance - (m_oConfig.m_fSkinWidth / fCosInto));
      const float fAdvance = std::min(fSafeTravel, fMoveLen);
      m_v3BasePosition += v3Dir * fAdvance;

      const float fLeftoverDist = std::max(0.0f, fMoveLen - fAdvance);
      if (fLeftoverDist <= kMinMoveDistance)
        break;

      core::math::Vec3 v3Leftover = v3Dir * fLeftoverDist;
      if (IsWalkableNormal(oHit.m_v3Normal))
      {
        // Slide up or along walkable ramp while preserving leftover travel distance.
        const float fInto = core::math::Dot(v3Leftover, oHit.m_v3Normal);
        core::math::Vec3 v3Slide = (fInto < 0.0f) ? (v3Leftover - oHit.m_v3Normal * fInto) : v3Leftover;
        const float fSlideLen = v3Slide.Length();
        if (fSlideLen > kMinMoveDistance)
          v3Remaining = v3Slide * (fLeftoverDist / fSlideLen);
        else
          break;
      }
      else
      {
        // Steep wall: restrict slide to horizontal plane so capsule cannot climb walls.
        oResult.m_bHitWall = true;
        core::math::Vec3 v3WallNormal(oHit.m_v3Normal.m_fX, 0.0f, oHit.m_v3Normal.m_fZ);
        const float fWallLenSq = v3WallNormal.LengthSquared();
        if (fWallLenSq > kMinMoveDistance * kMinMoveDistance)
        {
          v3WallNormal = v3WallNormal / std::sqrt(fWallLenSq);
          v3Leftover.m_fY = 0.0f;
          const float fIntoWall = core::math::Dot(v3Leftover, v3WallNormal);
          if (fIntoWall < 0.0f)
            v3Remaining = v3Leftover - v3WallNormal * fIntoWall;
          else
            v3Remaining = v3Leftover;
        }
        else
        {
          break;
        }
      }
    }

    // 3. Vertical movement (gravity / jump) + ground detection / downhill ramp snapping.
    const float fVerticalDisp = m_v3Velocity.m_fY * fDt;
    m_bGrounded = false;

    if (fVerticalDisp > kMinMoveDistance)
    {
      // Rising (jumping): sweep upward for ceiling, ignoring initial floor/wall grazing contacts.
      SQueryFilter oUpFilter = rFilter;
      oUpFilter.m_bHitInitialOverlap = false;
      const SCapsuleSweep oUpSweep(GetWorldCapsule(), core::math::Vec3::UnitY(),
                                   fVerticalDisp + m_oConfig.m_fSkinWidth, 0.0f);
      SSweepHit oUpHit{};
      ++oResult.m_uSweepCount;
      if (rWorld.SweepCapsule(oUpSweep, oUpHit, oUpFilter) && oUpHit.m_v3Normal.m_fY < -0.1f)
      {
        const float fSafeUp = std::max(0.0f, oUpHit.m_fDistance - m_oConfig.m_fSkinWidth);
        m_v3BasePosition.m_fY += std::min(fSafeUp, fVerticalDisp);
        m_v3Velocity.m_fY = 0.0f;
        oResult.m_bHitCeiling = true;
      }
      else
      {
        m_v3BasePosition.m_fY += fVerticalDisp;
      }
    }
    else
    {
      // Falling or staying grounded: start the downward probe raised by +m_fSkinWidth so we never
      // start within GJK tolerance of the floor, and maintain a clean m_fSkinWidth hover cushion.
      const float fFallDist = std::max(0.0f, -fVerticalDisp);
      float fDownSweepDist = fFallDist + m_oConfig.m_fSkinWidth * 2.0f + kGroundProbeDistance;
      if (bWasGrounded && !bJumpedThisStep)
      {
        const float fMaxSlopeDrop = fRequestedHorizDist * std::tan(m_oConfig.m_fMaxSlopeAngleRadians);
        fDownSweepDist = std::max(fDownSweepDist, m_oConfig.m_fGroundSnapDistance + fMaxSlopeDrop + m_oConfig.m_fSkinWidth);
      }

      SCapsule oProbeCapsule = GetWorldCapsule();
      oProbeCapsule.m_v3PointA.m_fY += m_oConfig.m_fSkinWidth;
      oProbeCapsule.m_v3PointB.m_fY += m_oConfig.m_fSkinWidth;
      // Slightly inset probe radius so adjacent vertical walls cannot block ground detection.
      const float fRadiusInset = std::min(m_oConfig.m_fSkinWidth * 0.5f, oProbeCapsule.m_fRadius * 0.1f);
      oProbeCapsule.m_fRadius -= fRadiusInset;
      oProbeCapsule.m_v3PointA.m_fY -= fRadiusInset;
      oProbeCapsule.m_v3PointB.m_fY += fRadiusInset;

      const SCapsuleSweep oDownSweep(oProbeCapsule, -core::math::Vec3::UnitY(), fDownSweepDist, 0.0f);
      SSweepHit oDownHit{};
      ++oResult.m_uSweepCount;
      if (rWorld.SweepCapsule(oDownSweep, oDownHit, rFilter))
      {
        if (oDownHit.IsInitialOverlap())
        {
          m_v3BasePosition +=
              oDownHit.m_v3Normal * (std::max(oDownHit.m_fPenetrationDepth, 0.0f) + m_oConfig.m_fSkinWidth);
          if (IsWalkableNormal(oDownHit.m_v3Normal))
          {
            m_bGrounded = true;
            m_v3GroundNormal = oDownHit.m_v3Normal;
            m_v3GroundPoint = oDownHit.m_v3Point;
            m_hGroundBody = oDownHit.m_hBody;
            m_v3Velocity.m_fY = 0.0f;
          }
        }
        else if (IsWalkableNormal(oDownHit.m_v3Normal))
        {
          // Actual gap from current capsule base to surface is (oDownHit.m_fDistance - m_fSkinWidth).
          // Desired gap is +m_fSkinWidth, so deltaY = oDownHit.m_fDistance - 2 * m_fSkinWidth.
          const float fSignedDown = oDownHit.m_fDistance - 2.0f * m_oConfig.m_fSkinWidth;
          const bool bWithinFallOrSnap =
              (fSignedDown <= fFallDist + kGroundProbeDistance) || (bWasGrounded && !bJumpedThisStep);
          if (bWithinFallOrSnap)
          {
            m_v3BasePosition.m_fY -= fSignedDown;
            m_bGrounded = true;
            m_v3GroundNormal = oDownHit.m_v3Normal;
            m_v3GroundPoint = oDownHit.m_v3Point;
            m_hGroundBody = oDownHit.m_hBody;
            m_v3Velocity.m_fY = 0.0f;
          }
          else
          {
            m_v3BasePosition.m_fY -= fFallDist;
          }
        }
        else
        {
          // Hit a steep slope below us: move down to impact without penetrating.
          const float fSafeDown = std::max(0.0f, oDownHit.m_fDistance - 2.0f * m_oConfig.m_fSkinWidth);
          m_v3BasePosition.m_fY -= std::min(fSafeDown, fFallDist);
        }
      }
      else
      {
        m_v3BasePosition.m_fY -= fFallDist;
      }
    }

    // Update effective world velocity from actual displacement.
    const core::math::Vec3 v3ActualDisp = m_v3BasePosition - v3PrevBase;
    m_v3Velocity.m_fX = v3ActualDisp.m_fX / fDt;
    m_v3Velocity.m_fZ = v3ActualDisp.m_fZ / fDt;
    if (m_bGrounded)
      m_v3Velocity.m_fY = 0.0f;

    oResult.m_bGrounded = m_bGrounded;
    oResult.m_v3GroundNormal = m_v3GroundNormal;
    oResult.m_v3GroundPoint = m_v3GroundPoint;
    oResult.m_hGroundBody = m_hGroundBody;
    return oResult;
  }
} // namespace physics
