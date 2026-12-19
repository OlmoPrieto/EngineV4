#pragma once

#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Plane.h"
#include "core/math/Vec3.h"

namespace core::math
{

enum class EFrustumPlane : uint32_t
{
  Left = 0u,
  Right = 1u,
  Bottom = 2u,
  Top = 3u,
  Near = 4u,
  Far = 5u,
  Count = 6u
};

// View frustum represented by 6 inward-facing planes (SignedDistance(P) >= 0 inside).
// Extracted via Gribb/Hartmann for Reverse-Z [0, 1] clip space:
//   Left   = Row3 + Row0  (w + x >= 0)
//   Right  = Row3 - Row0  (w - x >= 0)
//   Bottom = Row3 + Row1  (w + y >= 0)
//   Top    = Row3 - Row1  (w - y >= 0)
//   Near   = Row3 - Row2  (w - z >= 0, Reverse-Z near maps to z_ndc = 1)
//   Far    = Row2         (z >= 0,     Reverse-Z far  maps to z_ndc = 0)
struct alignas(16) Frustum
{
  Plane m_aoPlanes[6];

  constexpr Frustum() noexcept
    : m_aoPlanes{}
  {
  }

  [[nodiscard]] static Frustum FromViewProj(const Mat4& _m4ViewProj, bool _bNormalizePlanes = true) noexcept;

  [[nodiscard]] const Plane& GetPlane(EFrustumPlane _ePlane) const noexcept;
  [[nodiscard]] Plane& GetPlane(EFrustumPlane _ePlane) noexcept;

  [[nodiscard]] bool ContainsPoint(const Vec3& _v3Point) const noexcept;
  [[nodiscard]] bool IntersectsSphere(const Vec3& _v3Center, float _fRadius) const noexcept;
  [[nodiscard]] bool IntersectsAABB(const AABB& _oBox) const noexcept;
};

static_assert(sizeof(Frustum) == 96, "Frustum must be 96 bytes (6 x 16-byte Planes).");
static_assert(alignof(Frustum) == 16, "Frustum must be 16-byte aligned.");

} // namespace core::math
