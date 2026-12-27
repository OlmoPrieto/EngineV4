#pragma once

#include "core/math/AABB.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "render/Types.h"

#include <cstdint>
#include <vector>

namespace physics
{
  class CPhysicsWorld;
  struct SCapsule;
  struct SConvexHull;
} // namespace physics

namespace render
{
  inline constexpr std::uint32_t kDefaultDebugLineMaxSegments = 16384u;

  // Tightly packed 16-byte line vertex matching debug_lines.vert / debug_lines.metal:
  //   location 0: Float3 position
  //   location 1: UByte4Norm RGBA color
  struct SDebugLineVertex
  {
    float m_afPosition[3] = {0.0f, 0.0f, 0.0f};
    std::uint8_t m_auColor[4] = {255u, 255u, 255u, 255u};
  };

  static_assert(sizeof(SDebugLineVertex) == 16u, "SDebugLineVertex must be 16 bytes.");

  // Configuration for CDebugDraw::DrawPhysicsWorld().
  struct SPhysicsDebugDrawOptions
  {
    bool m_bDrawBroadphaseAABBs = true;
    bool m_bDrawColliders = true;
    bool m_bDrawContacts = true;
    bool m_bDrawVelocities = true;
    float m_fVelocityScale = 0.25f;
    float m_fContactNormalLength = 0.45f;
    std::uint32_t m_uCircleSegments = 16u;

    Color m_oStaticColliderColor{70, 210, 235, 255};
    Color m_oKinematicColliderColor{245, 200, 65, 255};
    Color m_oDynamicColliderColor{90, 240, 120, 255};
    Color m_oTriggerColliderColor{220, 110, 245, 255};
    Color m_oBroadphaseAABBColor{255, 165, 50, 180};
    Color m_oContactNormalColor{255, 70, 70, 255};
    Color m_oVelocityVectorColor{90, 165, 255, 255};
  };

  // Headless, zero-allocation-per-frame debug line geometry accumulator (F4-05b).
  // Pre-reserves a fixed vertex budget (2 vertices per segment) so Draw* calls never
  // allocate during a frame; excess segments beyond m_uMaxSegments are cleanly dropped.
  class CDebugDraw
  {
  public:
    explicit CDebugDraw(std::uint32_t uMaxSegments = kDefaultDebugLineMaxSegments);
    ~CDebugDraw() = default;

    // Resizes the reserved vertex budget (should be called at initialization, not per frame).
    void Reserve(std::uint32_t uMaxSegments);

    // Clears all accumulated segments while retaining allocated capacity.
    void Clear() noexcept;

    // Appends a single 3D line segment [v3From, v3To]. Returns false if capacity is full or inputs are non-finite.
    bool DrawLine(const core::math::Vec3 &v3From, const core::math::Vec3 &v3To, Color oColor) noexcept;

    // Appends the 12 wireframe edges of an axis-aligned bounding box.
    void DrawAABB(const core::math::AABB &rBounds, Color oColor) noexcept;

    // Appends the 12 wireframe edges of an oriented bounding box centered at v3Center.
    void DrawOBB(const core::math::Vec3 &v3Center,
                 const core::math::Vec3 &v3HalfExtents,
                 const core::math::Quat &qRotation,
                 Color oColor) noexcept;

    // Appends 3 orthogonal great circles representing a sphere.
    void DrawSphere(const core::math::Vec3 &v3Center,
                    float fRadius,
                    Color oColor,
                    std::uint32_t uSegments = 16u) noexcept;

    // Appends a wireframe capsule (end rings, 4 longitudinal rails, and hemisphere cap arcs).
    void DrawCapsule(const core::math::Vec3 &v3PointA,
                     const core::math::Vec3 &v3PointB,
                     float fRadius,
                     Color oColor,
                     std::uint32_t uSegments = 16u) noexcept;

    void DrawCapsule(const physics::SCapsule &rCapsule, Color oColor, std::uint32_t uSegments = 16u) noexcept;

    // Appends a wireframe convex hull transformed by (v3Position, qRotation).
    void DrawConvexHull(const physics::SConvexHull &rHull,
                        const core::math::Vec3 &v3Position,
                        const core::math::Quat &qRotation,
                        Color oColor) noexcept;

    // Appends a directed vector from v3Origin to v3Origin + v3Vector with an arrowhead.
    void DrawVector(const core::math::Vec3 &v3Origin,
                    const core::math::Vec3 &v3Vector,
                    Color oColor,
                    float fHeadScale = 0.2f) noexcept;

    // Appends RGB local coordinate axes (X=red, Y=green, Z=blue) at (v3Origin, qRotation).
    void DrawAxes(const core::math::Vec3 &v3Origin,
                  const core::math::Quat &qRotation = core::math::Quat::Identity(),
                  float fLength = 0.5f) noexcept;

    // Appends a ground reference grid in the XZ plane at height fY.
    void DrawGrid(float fHalfExtent,
                  float fStep,
                  float fY = 0.0f,
                  Color oColor = Color{70, 82, 100, 140}) noexcept;

    // Appends broadphase BVH fat AABBs, exact body colliders, contact normals, and velocity vectors.
    void DrawPhysicsWorld(const physics::CPhysicsWorld &rWorld,
                          const SPhysicsDebugDrawOptions &rOptions = SPhysicsDebugDrawOptions{}) noexcept;

    [[nodiscard]] const std::vector<SDebugLineVertex> &GetVertices() const noexcept
    {
      return m_vctVertices;
    }

    [[nodiscard]] const SDebugLineVertex *GetVertexData() const noexcept
    {
      return m_vctVertices.data();
    }

    [[nodiscard]] std::uint32_t GetVertexCount() const noexcept
    {
      return static_cast<std::uint32_t>(m_vctVertices.size());
    }

    [[nodiscard]] std::uint32_t GetSegmentCount() const noexcept
    {
      return static_cast<std::uint32_t>(m_vctVertices.size() / 2u);
    }

    [[nodiscard]] std::uint32_t GetMaxSegments() const noexcept
    {
      return m_uMaxSegments;
    }

    [[nodiscard]] std::uint32_t GetDroppedSegmentCount() const noexcept
    {
      return m_uDroppedSegments;
    }

    [[nodiscard]] bool IsEmpty() const noexcept
    {
      return m_vctVertices.empty();
    }

  private:
    std::vector<SDebugLineVertex> m_vctVertices;
    std::uint32_t m_uMaxSegments = 0u;
    std::uint32_t m_uDroppedSegments = 0u;
  };
} // namespace render
