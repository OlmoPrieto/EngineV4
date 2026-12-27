#include "render/DebugDraw.h"

#include "core/math/MathCommon.h"
#include "physics/CollisionShapes.h"
#include "physics/ConvexHull.h"
#include "physics/PhysicsWorld.h"

#include <algorithm>
#include <cmath>

namespace render
{
  namespace
  {
    [[nodiscard]] bool IsFiniteVec3(const core::math::Vec3 &v3Value) noexcept
    {
      return std::isfinite(v3Value.m_fX) && std::isfinite(v3Value.m_fY) && std::isfinite(v3Value.m_fZ);
    }

    void BuildOrthonormalBasis(const core::math::Vec3 &v3UnitAxis,
                               core::math::Vec3 &v3OutTangent,
                               core::math::Vec3 &v3OutBitangent) noexcept
    {
      const core::math::Vec3 v3Ref =
          (std::fabs(v3UnitAxis.m_fY) < 0.9f) ? core::math::Vec3::UnitY() : core::math::Vec3::UnitX();
      v3OutTangent = core::math::Cross(v3Ref, v3UnitAxis).Normalize();
      v3OutBitangent = core::math::Cross(v3UnitAxis, v3OutTangent).Normalize();
    }

    void DrawArc(CDebugDraw &rDebugDraw,
                 const core::math::Vec3 &v3Center,
                 const core::math::Vec3 &v3AxisU,
                 const core::math::Vec3 &v3AxisV,
                 float fRadius,
                 float fStartAngle,
                 float fEndAngle,
                 std::uint32_t uSteps,
                 Color oColor) noexcept
    {
      if (uSteps == 0u || !std::isfinite(fRadius) || fRadius <= 0.0f)
        return;

      const float fStepAngle = (fEndAngle - fStartAngle) / static_cast<float>(uSteps);
      core::math::Vec3 v3Prev =
          v3Center + (v3AxisU * std::cos(fStartAngle) + v3AxisV * std::sin(fStartAngle)) * fRadius;
      for (std::uint32_t uIdx = 1u; uIdx <= uSteps; ++uIdx)
      {
        const float fAngle = fStartAngle + fStepAngle * static_cast<float>(uIdx);
        const core::math::Vec3 v3Curr =
            v3Center + (v3AxisU * std::cos(fAngle) + v3AxisV * std::sin(fAngle)) * fRadius;
        (void)rDebugDraw.DrawLine(v3Prev, v3Curr, oColor);
        v3Prev = v3Curr;
      }
    }
  } // namespace

  CDebugDraw::CDebugDraw(std::uint32_t uMaxSegments)
  {
    Reserve(uMaxSegments);
  }

  void CDebugDraw::Reserve(std::uint32_t uMaxSegments)
  {
    m_uMaxSegments = uMaxSegments;
    m_vctVertices.clear();
    m_vctVertices.reserve(static_cast<std::size_t>(m_uMaxSegments) * 2u);
    m_uDroppedSegments = 0u;
  }

  void CDebugDraw::Clear() noexcept
  {
    m_vctVertices.clear();
    m_uDroppedSegments = 0u;
  }

  bool CDebugDraw::DrawLine(const core::math::Vec3 &v3From, const core::math::Vec3 &v3To, Color oColor) noexcept
  {
    if (!IsFiniteVec3(v3From) || !IsFiniteVec3(v3To))
      return false;

    if (m_vctVertices.size() + 2u > static_cast<std::size_t>(m_uMaxSegments) * 2u)
    {
      ++m_uDroppedSegments;
      return false;
    }

    SDebugLineVertex oV0{};
    oV0.m_afPosition[0] = v3From.m_fX;
    oV0.m_afPosition[1] = v3From.m_fY;
    oV0.m_afPosition[2] = v3From.m_fZ;
    oV0.m_auColor[0] = oColor.r;
    oV0.m_auColor[1] = oColor.g;
    oV0.m_auColor[2] = oColor.b;
    oV0.m_auColor[3] = oColor.a;

    SDebugLineVertex oV1{};
    oV1.m_afPosition[0] = v3To.m_fX;
    oV1.m_afPosition[1] = v3To.m_fY;
    oV1.m_afPosition[2] = v3To.m_fZ;
    oV1.m_auColor[0] = oColor.r;
    oV1.m_auColor[1] = oColor.g;
    oV1.m_auColor[2] = oColor.b;
    oV1.m_auColor[3] = oColor.a;

    m_vctVertices.push_back(oV0);
    m_vctVertices.push_back(oV1);
    return true;
  }

  void CDebugDraw::DrawAABB(const core::math::AABB &rBounds, Color oColor) noexcept
  {
    if (!rBounds.IsValid())
      return;

    const core::math::Vec3 &v3Min = rBounds.m_v3Min;
    const core::math::Vec3 &v3Max = rBounds.m_v3Max;

    const core::math::Vec3 av3Corners[8] = {
        {v3Min.m_fX, v3Min.m_fY, v3Min.m_fZ},
        {v3Max.m_fX, v3Min.m_fY, v3Min.m_fZ},
        {v3Max.m_fX, v3Max.m_fY, v3Min.m_fZ},
        {v3Min.m_fX, v3Max.m_fY, v3Min.m_fZ},
        {v3Min.m_fX, v3Min.m_fY, v3Max.m_fZ},
        {v3Max.m_fX, v3Min.m_fY, v3Max.m_fZ},
        {v3Max.m_fX, v3Max.m_fY, v3Max.m_fZ},
        {v3Min.m_fX, v3Max.m_fY, v3Max.m_fZ},
    };

    // Bottom face (-Z), top face (+Z), and 4 connecting edges.
    constexpr std::uint8_t auEdges[12][2] = {
        {0u, 1u}, {1u, 2u}, {2u, 3u}, {3u, 0u},
        {4u, 5u}, {5u, 6u}, {6u, 7u}, {7u, 4u},
        {0u, 4u}, {1u, 5u}, {2u, 6u}, {3u, 7u},
    };

    for (const auto &aEdge : auEdges)
      (void)DrawLine(av3Corners[aEdge[0]], av3Corners[aEdge[1]], oColor);
  }

  void CDebugDraw::DrawOBB(const core::math::Vec3 &v3Center,
                           const core::math::Vec3 &v3HalfExtents,
                           const core::math::Quat &qRotation,
                           Color oColor) noexcept
  {
    if (!IsFiniteVec3(v3Center) || !IsFiniteVec3(v3HalfExtents))
      return;

    const core::math::Vec3 v3AxisX = qRotation.Rotate(core::math::Vec3(v3HalfExtents.m_fX, 0.0f, 0.0f));
    const core::math::Vec3 v3AxisY = qRotation.Rotate(core::math::Vec3(0.0f, v3HalfExtents.m_fY, 0.0f));
    const core::math::Vec3 v3AxisZ = qRotation.Rotate(core::math::Vec3(0.0f, 0.0f, v3HalfExtents.m_fZ));

    const core::math::Vec3 av3Corners[8] = {
        v3Center - v3AxisX - v3AxisY - v3AxisZ,
        v3Center + v3AxisX - v3AxisY - v3AxisZ,
        v3Center + v3AxisX + v3AxisY - v3AxisZ,
        v3Center - v3AxisX + v3AxisY - v3AxisZ,
        v3Center - v3AxisX - v3AxisY + v3AxisZ,
        v3Center + v3AxisX - v3AxisY + v3AxisZ,
        v3Center + v3AxisX + v3AxisY + v3AxisZ,
        v3Center - v3AxisX + v3AxisY + v3AxisZ,
    };

    constexpr std::uint8_t auEdges[12][2] = {
        {0u, 1u}, {1u, 2u}, {2u, 3u}, {3u, 0u},
        {4u, 5u}, {5u, 6u}, {6u, 7u}, {7u, 4u},
        {0u, 4u}, {1u, 5u}, {2u, 6u}, {3u, 7u},
    };

    for (const auto &aEdge : auEdges)
      (void)DrawLine(av3Corners[aEdge[0]], av3Corners[aEdge[1]], oColor);
  }

  void CDebugDraw::DrawSphere(const core::math::Vec3 &v3Center,
                              float fRadius,
                              Color oColor,
                              std::uint32_t uSegments) noexcept
  {
    if (!IsFiniteVec3(v3Center) || !std::isfinite(fRadius) || fRadius <= 0.0f)
      return;

    const std::uint32_t uSafeSegments = std::max(uSegments, 6u);
    DrawArc(*this, v3Center, core::math::Vec3::UnitX(), core::math::Vec3::UnitY(), fRadius, 0.0f, core::math::kTwoPi,
            uSafeSegments, oColor);
    DrawArc(*this, v3Center, core::math::Vec3::UnitX(), core::math::Vec3::UnitZ(), fRadius, 0.0f, core::math::kTwoPi,
            uSafeSegments, oColor);
    DrawArc(*this, v3Center, core::math::Vec3::UnitY(), core::math::Vec3::UnitZ(), fRadius, 0.0f, core::math::kTwoPi,
            uSafeSegments, oColor);
  }

  void CDebugDraw::DrawCapsule(const core::math::Vec3 &v3PointA,
                               const core::math::Vec3 &v3PointB,
                               float fRadius,
                               Color oColor,
                               std::uint32_t uSegments) noexcept
  {
    if (!IsFiniteVec3(v3PointA) || !IsFiniteVec3(v3PointB) || !std::isfinite(fRadius) || fRadius <= 0.0f)
      return;

    const core::math::Vec3 v3AxisRaw = v3PointB - v3PointA;
    const float fAxisLenSq = v3AxisRaw.LengthSquared();
    if (fAxisLenSq <= core::math::kEpsilon * core::math::kEpsilon)
    {
      DrawSphere((v3PointA + v3PointB) * 0.5f, fRadius, oColor, uSegments);
      return;
    }

    const std::uint32_t uSafeSegments = std::max(uSegments, 8u);
    const std::uint32_t uHalfSegments = std::max(uSafeSegments / 2u, 4u);

    const core::math::Vec3 v3Up = v3AxisRaw / std::sqrt(fAxisLenSq);
    core::math::Vec3 v3Right = core::math::Vec3::Zero();
    core::math::Vec3 v3Forward = core::math::Vec3::Zero();
    BuildOrthonormalBasis(v3Up, v3Right, v3Forward);

    // End rings at PointA and PointB.
    DrawArc(*this, v3PointA, v3Right, v3Forward, fRadius, 0.0f, core::math::kTwoPi, uSafeSegments, oColor);
    DrawArc(*this, v3PointB, v3Right, v3Forward, fRadius, 0.0f, core::math::kTwoPi, uSafeSegments, oColor);

    // 4 longitudinal cylinder rails.
    (void)DrawLine(v3PointA + v3Right * fRadius, v3PointB + v3Right * fRadius, oColor);
    (void)DrawLine(v3PointA - v3Right * fRadius, v3PointB - v3Right * fRadius, oColor);
    (void)DrawLine(v3PointA + v3Forward * fRadius, v3PointB + v3Forward * fRadius, oColor);
    (void)DrawLine(v3PointA - v3Forward * fRadius, v3PointB - v3Forward * fRadius, oColor);

    // Top hemisphere cap arcs around PointB (+v3Up).
    DrawArc(*this, v3PointB, v3Right, v3Up, fRadius, 0.0f, core::math::kPi, uHalfSegments, oColor);
    DrawArc(*this, v3PointB, v3Forward, v3Up, fRadius, 0.0f, core::math::kPi, uHalfSegments, oColor);

    // Bottom hemisphere cap arcs around PointA (-v3Up).
    DrawArc(*this, v3PointA, v3Right, -v3Up, fRadius, 0.0f, core::math::kPi, uHalfSegments, oColor);
    DrawArc(*this, v3PointA, v3Forward, -v3Up, fRadius, 0.0f, core::math::kPi, uHalfSegments, oColor);
  }

  void CDebugDraw::DrawCapsule(const physics::SCapsule &rCapsule, Color oColor, std::uint32_t uSegments) noexcept
  {
    if (!rCapsule.IsValid())
      return;
    DrawCapsule(rCapsule.m_v3PointA, rCapsule.m_v3PointB, rCapsule.m_fRadius, oColor, uSegments);
  }

  void CDebugDraw::DrawConvexHull(const physics::SConvexHull &rHull,
                                  const core::math::Vec3 &v3Position,
                                  const core::math::Quat &qRotation,
                                  Color oColor) noexcept
  {
    if (!rHull.IsValid())
      return;

    // Draw local bounding box as OBB plus small vertex markers at each hull extreme vertex.
    const core::math::Vec3 v3LocalCenter = rHull.m_oLocalBounds.Center();
    const core::math::Vec3 v3HalfExtents = rHull.m_oLocalBounds.Extents();
    DrawOBB(v3Position + qRotation.Rotate(v3LocalCenter), v3HalfExtents, qRotation, oColor);

    const core::math::Vec3 v3WorldCentroid = v3Position + qRotation.Rotate(rHull.m_v3Centroid);
    for (std::uint32_t uIdx = 0u; uIdx < rHull.m_uVertexCount; ++uIdx)
    {
      const core::math::Vec3 v3WorldVtx = v3Position + qRotation.Rotate(rHull.m_av3Vertices[uIdx]);
      (void)DrawLine(v3WorldCentroid, v3WorldVtx, Color{oColor.r, oColor.g, oColor.b, 120u});
    }
  }

  void CDebugDraw::DrawVector(const core::math::Vec3 &v3Origin,
                              const core::math::Vec3 &v3Vector,
                              Color oColor,
                              float fHeadScale) noexcept
  {
    if (!IsFiniteVec3(v3Origin) || !IsFiniteVec3(v3Vector))
      return;

    const float fLenSq = v3Vector.LengthSquared();
    if (fLenSq <= core::math::kEpsilon * core::math::kEpsilon)
      return;

    const float fLen = std::sqrt(fLenSq);
    const core::math::Vec3 v3Dir = v3Vector / fLen;
    const core::math::Vec3 v3Tip = v3Origin + v3Vector;
    (void)DrawLine(v3Origin, v3Tip, oColor);

    const float fClampedScale = std::clamp(fHeadScale, 0.05f, 0.5f);
    const float fHeadLen = fLen * fClampedScale;
    const float fHeadWidth = fHeadLen * 0.45f;

    core::math::Vec3 v3Right = core::math::Vec3::Zero();
    core::math::Vec3 v3Up = core::math::Vec3::Zero();
    BuildOrthonormalBasis(v3Dir, v3Right, v3Up);

    const core::math::Vec3 v3HeadBase = v3Tip - v3Dir * fHeadLen;
    (void)DrawLine(v3Tip, v3HeadBase + v3Right * fHeadWidth, oColor);
    (void)DrawLine(v3Tip, v3HeadBase - v3Right * fHeadWidth, oColor);
    (void)DrawLine(v3Tip, v3HeadBase + v3Up * fHeadWidth, oColor);
    (void)DrawLine(v3Tip, v3HeadBase - v3Up * fHeadWidth, oColor);
  }

  void CDebugDraw::DrawAxes(const core::math::Vec3 &v3Origin,
                            const core::math::Quat &qRotation,
                            float fLength) noexcept
  {
    if (!IsFiniteVec3(v3Origin) || !std::isfinite(fLength) || fLength <= 0.0f)
      return;

    DrawVector(v3Origin, qRotation.Rotate(core::math::Vec3(fLength, 0.0f, 0.0f)), Color{235, 70, 70, 255}, 0.18f);
    DrawVector(v3Origin, qRotation.Rotate(core::math::Vec3(0.0f, fLength, 0.0f)), Color{70, 225, 90, 255}, 0.18f);
    DrawVector(v3Origin, qRotation.Rotate(core::math::Vec3(0.0f, 0.0f, fLength)), Color{75, 145, 245, 255}, 0.18f);
  }

  void CDebugDraw::DrawGrid(float fHalfExtent, float fStep, float fY, Color oColor) noexcept
  {
    if (!std::isfinite(fHalfExtent) || !std::isfinite(fStep) || !std::isfinite(fY) || fHalfExtent <= 0.0f ||
        fStep <= 1e-3f)
      return;

    const int iSteps = static_cast<int>(std::floor(fHalfExtent / fStep));
    const float fExtent = static_cast<float>(iSteps) * fStep;
    for (int iIdx = -iSteps; iIdx <= iSteps; ++iIdx)
    {
      const float fCoord = static_cast<float>(iIdx) * fStep;
      (void)DrawLine(core::math::Vec3(fCoord, fY, -fExtent), core::math::Vec3(fCoord, fY, fExtent), oColor);
      (void)DrawLine(core::math::Vec3(-fExtent, fY, fCoord), core::math::Vec3(fExtent, fY, fCoord), oColor);
    }
  }

  void CDebugDraw::DrawPhysicsWorld(const physics::CPhysicsWorld &rWorld,
                                    const SPhysicsDebugDrawOptions &rOptions) noexcept
  {
    const physics::CRigidBodyPool &rPool = rWorld.GetBodyPool();
    const physics::CDynamicBVH &rBvh = rWorld.GetBroadphase();
    const std::uint32_t uCount = rPool.Size();

    const core::math::Vec3 *pPositions = rPool.Positions();
    const core::math::Quat *pRotations = rPool.Rotations();
    const core::math::Vec3 *pVelocities = rPool.LinearVelocities();
    const physics::SBodyShape *pShapes = rPool.Shapes();
    const physics::ProxyId *pProxies = rPool.ProxyIds();
    const physics::EBodyType *pTypes = rPool.BodyTypes();
    const std::uint32_t *pFlags = rPool.Flags();

    for (std::uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      if ((pFlags[uIdx] & physics::ToBodyFlags(physics::EBodyFlags::Enabled)) == 0u)
        continue;

      const core::math::Vec3 &v3Pos = pPositions[uIdx];
      const core::math::Quat &qRot = pRotations[uIdx];
      const physics::SBodyShape &rShape = pShapes[uIdx];
      const bool bIsTrigger = (pFlags[uIdx] & physics::ToBodyFlags(physics::EBodyFlags::IsTrigger)) != 0u;

      if (rOptions.m_bDrawBroadphaseAABBs && pProxies[uIdx] != physics::kNullProxy &&
          rBvh.IsValidProxy(pProxies[uIdx]))
      {
        DrawAABB(rBvh.GetFatAABB(pProxies[uIdx]), rOptions.m_oBroadphaseAABBColor);
      }

      if (rOptions.m_bDrawColliders)
      {
        Color oColor = rOptions.m_oStaticColliderColor;
        if (bIsTrigger)
          oColor = rOptions.m_oTriggerColliderColor;
        else if (pTypes[uIdx] == physics::EBodyType::Kinematic)
          oColor = rOptions.m_oKinematicColliderColor;
        else if (pTypes[uIdx] == physics::EBodyType::Dynamic)
          oColor = rOptions.m_oDynamicColliderColor;

        const core::math::Vec3 v3WorldCenter = v3Pos + qRot.Rotate(rShape.m_v3LocalOffset);
        switch (rShape.m_eType)
        {
        case physics::EBodyShapeType::Sphere:
          DrawSphere(v3WorldCenter, rShape.m_fRadius, oColor, rOptions.m_uCircleSegments);
          break;
        case physics::EBodyShapeType::Box:
          DrawOBB(v3WorldCenter, rShape.m_v3HalfExtents, qRot, oColor);
          break;
        case physics::EBodyShapeType::Capsule:
        {
          const core::math::Vec3 v3HalfAxis = qRot.Rotate(core::math::Vec3(0.0f, rShape.GetCapsuleHalfHeight(), 0.0f));
          DrawCapsule(v3WorldCenter - v3HalfAxis, v3WorldCenter + v3HalfAxis, rShape.m_fRadius, oColor,
                      rOptions.m_uCircleSegments);
          break;
        }
        case physics::EBodyShapeType::ConvexHull:
        {
          const physics::SConvexHull *pHull = rWorld.GetConvexHull(rShape.m_uConvexHullIndex);
          if (pHull != nullptr)
            DrawConvexHull(*pHull, v3WorldCenter, qRot, oColor);
          break;
        }
        }
      }

      if (rOptions.m_bDrawVelocities && pTypes[uIdx] != physics::EBodyType::Static)
      {
        const core::math::Vec3 v3ScaledVel = pVelocities[uIdx] * rOptions.m_fVelocityScale;
        if (v3ScaledVel.LengthSquared() > 1e-4f)
          DrawVector(v3Pos, v3ScaledVel, rOptions.m_oVelocityVectorColor, 0.22f);
      }
    }

    if (rOptions.m_bDrawContacts)
    {
      const auto &vctManifolds = rWorld.GetContactManifolds();
      for (const physics::SBodyContactManifold &rBodyManifold : vctManifolds)
      {
        const physics::SContactManifold &rManifold = rBodyManifold.m_oManifold;
        for (std::uint32_t uPt = 0u; uPt < rManifold.m_uPointCount; ++uPt)
        {
          const core::math::Vec3 &v3Point = rManifold.m_aPoints[uPt].m_v3PositionOnA;
          DrawVector(v3Point, rManifold.m_v3Normal * rOptions.m_fContactNormalLength,
                     rOptions.m_oContactNormalColor, 0.25f);
        }
      }
    }
  }
} // namespace render
