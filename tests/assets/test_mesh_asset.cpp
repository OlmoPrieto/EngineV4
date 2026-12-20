#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "assets/MeshAsset.h"
#include "assets/MeshImporter.h"
#include "core/math/MathCommon.h"
#include "scene/SceneHandles.h"

#include <cmath>
#include <memory>
#include <type_traits>

namespace
{

class CDummyMeshImporter final : public assets::IMeshImporter
{
public:
  bool ImportFile(std::string_view _sFilePath, assets::MeshAsset& _rOutMesh) override
  {
    if (_sFilePath.find("missing") != std::string_view::npos)
    {
      return false;
    }

    assets::MeshVertex oV0{};
    oV0.m_v3Position = core::math::Vec3(0.0f, 0.0f, 0.0f);
    oV0.m_v3Normal = core::math::Vec3::Zero();
    oV0.m_v2Uv = core::math::Vec2(0.0f, 0.0f);
    oV0.m_v4Tangent = core::math::Vec4::Zero();

    assets::MeshVertex oV1{};
    oV1.m_v3Position = core::math::Vec3(2.0f, 0.0f, 0.0f);
    oV1.m_v3Normal = core::math::Vec3::Zero();
    oV1.m_v2Uv = core::math::Vec2(1.0f, 0.0f);
    oV1.m_v4Tangent = core::math::Vec4::Zero();

    assets::MeshVertex oV2{};
    oV2.m_v3Position = core::math::Vec3(0.0f, 3.0f, 0.0f);
    oV2.m_v3Normal = core::math::Vec3::Zero();
    oV2.m_v2Uv = core::math::Vec2(0.0f, 1.0f);
    oV2.m_v4Tangent = core::math::Vec4::Zero();

    _rOutMesh.m_vctVertices = {oV0, oV1, oV2};
    _rOutMesh.m_vctIndices = {0u, 1u, 2u};

    assets::MeshSubmesh oSubmesh{};
    oSubmesh.m_uFirstIndex = 0u;
    oSubmesh.m_uIndexCount = 3u;
    oSubmesh.m_uBaseVertex = 0u;
    oSubmesh.m_uMaterialSlot = 0u;
    _rOutMesh.m_vctSubmeshes = {oSubmesh};

    _rOutMesh.Finalize();
    return true;
  }
};

} // namespace

TEST_CASE("MeshAsset handle binding and memory layout", "[assets][mesh]")
{
  STATIC_REQUIRE(std::is_same_v<assets::AssetHandle<assets::MeshAsset>, scene::MeshHandle>);
  STATIC_REQUIRE(sizeof(assets::MeshVertex) == 48u);
  STATIC_REQUIRE(alignof(assets::MeshVertex) == 16u);
  STATIC_REQUIRE(sizeof(assets::MeshSubmesh) == 40u);
  STATIC_REQUIRE(std::is_nothrow_destructible_v<assets::MeshAsset>);
  STATIC_REQUIRE(std::is_move_constructible_v<assets::MeshAsset>);
  STATIC_REQUIRE(std::is_move_assignable_v<assets::MeshAsset>);

  assets::MeshAsset oEmpty;
  CHECK(oEmpty.IsEmpty());
  CHECK(oEmpty.VertexCount() == 0u);
  CHECK(oEmpty.IndexCount() == 0u);
  CHECK(oEmpty.TriangleCount() == 0u);
  CHECK(oEmpty.SubmeshCount() == 0u);
  CHECK_FALSE(oEmpty.m_oLocalBounds.IsValid());
}

TEST_CASE("MeshAsset generates Right-Handed CCW normals, orthonormal tangents, and local AABB", "[assets][mesh]")
{
  assets::MeshAsset oMesh;

  assets::MeshVertex oV0{};
  oV0.m_v3Position = core::math::Vec3(-1.0f, -2.0f, 0.5f);
  oV0.m_v3Normal = core::math::Vec3::Zero();
  oV0.m_v2Uv = core::math::Vec2(0.0f, 0.0f);
  oV0.m_v4Tangent = core::math::Vec4::Zero();

  assets::MeshVertex oV1{};
  oV1.m_v3Position = core::math::Vec3(3.0f, -2.0f, 0.5f);
  oV1.m_v3Normal = core::math::Vec3::Zero();
  oV1.m_v2Uv = core::math::Vec2(1.0f, 0.0f);
  oV1.m_v4Tangent = core::math::Vec4::Zero();

  assets::MeshVertex oV2{};
  oV2.m_v3Position = core::math::Vec3(-1.0f, 4.0f, 0.5f);
  oV2.m_v3Normal = core::math::Vec3::Zero();
  oV2.m_v2Uv = core::math::Vec2(0.0f, 1.0f);
  oV2.m_v4Tangent = core::math::Vec4::Zero();

  oMesh.m_vctVertices = {oV0, oV1, oV2};
  oMesh.m_vctIndices = {0u, 1u, 2u};

  assets::MeshSubmesh oSubmesh{};
  oSubmesh.m_uFirstIndex = 0u;
  oSubmesh.m_uIndexCount = 3u;
  oSubmesh.m_uBaseVertex = 0u;
  oSubmesh.m_uMaterialSlot = 2u;
  oMesh.m_vctSubmeshes = {oSubmesh};

  oMesh.Finalize();

  REQUIRE_FALSE(oMesh.IsEmpty());
  REQUIRE(oMesh.VertexCount() == 3u);
  REQUIRE(oMesh.IndexCount() == 3u);
  REQUIRE(oMesh.TriangleCount() == 1u);
  REQUIRE(oMesh.SubmeshCount() == 1u);

  for (const assets::MeshVertex& rVertex : oMesh.m_vctVertices)
  {
    // Edge1 = (+4, 0, 0), Edge2 = (0, +6, 0) => Cross = (0, 0, +24) => Normal = (0, 0, +1).
    CHECK(core::math::NearlyEqual(rVertex.m_v3Normal, core::math::Vec3(0.0f, 0.0f, 1.0f)));
    // +U points along +X, +V points along +Y => Tangent = (+1, 0, 0), Bitangent = (+Y) = Cross(N, T) => w = +1.
    CHECK(core::math::NearlyEqual(rVertex.m_v4Tangent.XYZ(), core::math::Vec3(1.0f, 0.0f, 0.0f)));
    CHECK(core::math::NearlyEqual(rVertex.m_v4Tangent.m_fW, 1.0f));
    CHECK(std::fabs(core::math::Dot(rVertex.m_v3Normal, rVertex.m_v4Tangent.XYZ())) < 1.0e-5f);
  }

  REQUIRE(oMesh.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Min, core::math::Vec3(-1.0f, -2.0f, 0.5f)));
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Max, core::math::Vec3(3.0f, 4.0f, 0.5f)));

  REQUIRE(oMesh.m_vctSubmeshes[0].m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(oMesh.m_vctSubmeshes[0].m_oLocalBounds, oMesh.m_oLocalBounds));
}

TEST_CASE("MeshAsset tangent handedness detects mirrored UVs and handles degenerate UVs", "[assets][mesh]")
{
  SECTION("Mirrored UVs produce negative handedness (w = -1)")
  {
    assets::MeshAsset oMesh;

    assets::MeshVertex oV0{};
    oV0.m_v3Position = core::math::Vec3(0.0f, 0.0f, 0.0f);
    oV0.m_v3Normal = core::math::Vec3(0.0f, 0.0f, 1.0f);
    oV0.m_v2Uv = core::math::Vec2(0.0f, 1.0f);
    oV0.m_v4Tangent = core::math::Vec4::Zero();

    assets::MeshVertex oV1{};
    oV1.m_v3Position = core::math::Vec3(1.0f, 0.0f, 0.0f);
    oV1.m_v3Normal = core::math::Vec3(0.0f, 0.0f, 1.0f);
    oV1.m_v2Uv = core::math::Vec2(1.0f, 1.0f);
    oV1.m_v4Tangent = core::math::Vec4::Zero();

    assets::MeshVertex oV2{};
    oV2.m_v3Position = core::math::Vec3(0.0f, 1.0f, 0.0f);
    oV2.m_v3Normal = core::math::Vec3(0.0f, 0.0f, 1.0f);
    oV2.m_v2Uv = core::math::Vec2(0.0f, 0.0f);
    oV2.m_v4Tangent = core::math::Vec4::Zero();

    oMesh.m_vctVertices = {oV0, oV1, oV2};
    oMesh.m_vctIndices = {0u, 1u, 2u};
    oMesh.GenerateMissingTangents();

    for (const assets::MeshVertex& rVertex : oMesh.m_vctVertices)
    {
      CHECK(core::math::NearlyEqual(rVertex.m_v4Tangent.XYZ(), core::math::Vec3(1.0f, 0.0f, 0.0f)));
      CHECK(core::math::NearlyEqual(rVertex.m_v4Tangent.m_fW, -1.0f));
    }
  }

  SECTION("Degenerate UVs fall back to deterministic orthonormal tangent basis")
  {
    assets::MeshAsset oMesh;

    assets::MeshVertex oV0{};
    oV0.m_v3Position = core::math::Vec3(0.0f, 0.0f, 0.0f);
    oV0.m_v3Normal = core::math::Vec3(0.0f, 1.0f, 0.0f);
    oV0.m_v2Uv = core::math::Vec2(0.5f, 0.5f);
    oV0.m_v4Tangent = core::math::Vec4::Zero();

    assets::MeshVertex oV1 = oV0;
    oV1.m_v3Position = core::math::Vec3(1.0f, 0.0f, 0.0f);

    assets::MeshVertex oV2 = oV0;
    oV2.m_v3Position = core::math::Vec3(0.0f, 0.0f, -1.0f);

    oMesh.m_vctVertices = {oV0, oV1, oV2};
    oMesh.m_vctIndices = {0u, 1u, 2u};
    oMesh.GenerateMissingTangents();

    for (const assets::MeshVertex& rVertex : oMesh.m_vctVertices)
    {
      const core::math::Vec3 v3T = rVertex.m_v4Tangent.XYZ();
      CHECK(core::math::NearlyEqual(v3T.Length(), 1.0f));
      CHECK(std::fabs(core::math::Dot(rVertex.m_v3Normal, v3T)) < 1.0e-5f);
      CHECK((core::math::NearlyEqual(rVertex.m_v4Tangent.m_fW, 1.0f) ||
             core::math::NearlyEqual(rVertex.m_v4Tangent.m_fW, -1.0f)));
    }
  }
}

TEST_CASE("IMeshImporter integrates with CAssetManager using scene::MeshHandle", "[assets][mesh]")
{
  assets::CAssetManager oManager;
  oManager.SetAssetRoot("assets/meshes");

  REQUIRE(oManager.RegisterLoader<assets::MeshAsset>(
      {assets::kExtGltf, assets::kExtGlb, assets::kExtFbx, assets::kExtObj},
      std::make_unique<CDummyMeshImporter>()));

  assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
  const scene::MeshHandle hMesh = oManager.Load<assets::MeshAsset>("hero.glb", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hMesh.IsValid());

  const assets::MeshAsset* pMesh = oManager.Get(hMesh);
  REQUIRE(pMesh != nullptr);
  CHECK(pMesh->VertexCount() == 3u);
  CHECK(pMesh->IndexCount() == 3u);
  CHECK(pMesh->m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(pMesh->m_oLocalBounds.m_v3Max, core::math::Vec3(2.0f, 3.0f, 0.0f)));

  // Failure path leaves no cached handle.
  const scene::MeshHandle hMissing = oManager.Load<assets::MeshAsset>("missing.obj", &eStatus);
  CHECK(eStatus == assets::EAssetLoadStatus::LoadFailed);
  CHECK_FALSE(hMissing.IsValid());

  REQUIRE(oManager.Unload(hMesh));
  CHECK(oManager.Get(hMesh) == nullptr);
  CHECK_FALSE(oManager.IsLoaded(hMesh));
}
