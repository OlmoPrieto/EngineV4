#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "scene/SceneHandles.h"

#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>

namespace
{

struct MockMeshAsset
{
  std::string m_sSourceExtension;
  std::string m_sResolvedPath;
  uint32_t m_uVertexCount = 0u;
  bool m_bUnloaded = false;
};

struct MockMaterialAsset
{
  std::string m_sName;
  float m_fRoughness = 0.5f;
  scene::ParticleEffectHandle m_hLinkedEffect = scene::ParticleEffectHandle::Invalid();
};

struct MockParticleAsset
{
  std::string m_sEffectPath;
  uint32_t m_uMaxParticles = 0u;
};

} // namespace

// Verify ASSETS_BIND_HANDLE_TAG maps engine asset types directly onto scene generational handles.
ASSETS_BIND_HANDLE_TAG(MockMeshAsset, scene::MeshTag)
ASSETS_BIND_HANDLE_TAG(MockMaterialAsset, scene::MaterialTag)
ASSETS_BIND_HANDLE_TAG(MockParticleAsset, scene::ParticleEffectTag)

namespace
{

struct LoaderCounters
{
  uint32_t m_uLoadCalls = 0u;
  uint32_t m_uUnloadCalls = 0u;
  bool m_bFailNextLoad = false;
};

class CMockMeshLoader final : public assets::IAssetLoader<MockMeshAsset>
{
public:
  explicit CMockMeshLoader(LoaderCounters* _pCounters, uint32_t _uBaseVertices) noexcept
    : m_pCounters(_pCounters)
    , m_uBaseVertices(_uBaseVertices)
  {
  }

  bool Load(const assets::AssetLoadContext& _rContext, MockMeshAsset& _rOutAsset) override
  {
    if (m_pCounters != nullptr)
    {
      ++m_pCounters->m_uLoadCalls;
      if (m_pCounters->m_bFailNextLoad)
      {
        m_pCounters->m_bFailNextLoad = false;
        return false;
      }
    }

    _rOutAsset.m_sSourceExtension = std::string(_rContext.m_sExtension);
    _rOutAsset.m_sResolvedPath = std::string(_rContext.m_sResolvedPath);
    _rOutAsset.m_uVertexCount = m_uBaseVertices;
    _rOutAsset.m_bUnloaded = false;
    return true;
  }

  void Unload(MockMeshAsset& _rAsset) noexcept override
  {
    _rAsset.m_bUnloaded = true;
    if (m_pCounters != nullptr)
    {
      ++m_pCounters->m_uUnloadCalls;
    }
  }

private:
  LoaderCounters* m_pCounters = nullptr;
  uint32_t m_uBaseVertices = 0u;
};

class CMockParticleLoader final : public assets::IAssetLoader<MockParticleAsset>
{
public:
  explicit CMockParticleLoader(LoaderCounters* _pCounters) noexcept
    : m_pCounters(_pCounters)
  {
  }

  bool Load(const assets::AssetLoadContext& _rContext, MockParticleAsset& _rOutAsset) override
  {
    if (m_pCounters != nullptr)
    {
      ++m_pCounters->m_uLoadCalls;
      if (m_pCounters->m_bFailNextLoad)
      {
        m_pCounters->m_bFailNextLoad = false;
        return false;
      }
    }

    _rOutAsset.m_sEffectPath = std::string(_rContext.m_sVirtualPath);
    _rOutAsset.m_uMaxParticles = 1024u;
    return true;
  }

  void Unload(MockParticleAsset& _rAsset) noexcept override
  {
    _rAsset.m_uMaxParticles = 0u;
    if (m_pCounters != nullptr)
    {
      ++m_pCounters->m_uUnloadCalls;
    }
  }

private:
  LoaderCounters* m_pCounters = nullptr;
};

class CMockMaterialLoader final : public assets::IAssetLoader<MockMaterialAsset>
{
public:
  explicit CMockMaterialLoader(LoaderCounters* _pCounters, std::string _sSubParticlePath = {})
    : m_pCounters(_pCounters)
    , m_sSubParticlePath(std::move(_sSubParticlePath))
  {
  }

  bool Load(const assets::AssetLoadContext& _rContext, MockMaterialAsset& _rOutAsset) override
  {
    if (m_pCounters != nullptr)
    {
      ++m_pCounters->m_uLoadCalls;
      if (m_pCounters->m_bFailNextLoad)
      {
        m_pCounters->m_bFailNextLoad = false;
        return false;
      }
    }

    _rOutAsset.m_sName = std::string(_rContext.m_sVirtualPath);
    _rOutAsset.m_fRoughness = 0.25f;

    // Exercise re-entrant sub-asset loading via AssetLoadContext::m_pAssetManager.
    if (!m_sSubParticlePath.empty() && _rContext.m_pAssetManager != nullptr)
    {
      _rOutAsset.m_hLinkedEffect =
          _rContext.m_pAssetManager->Load<MockParticleAsset>(m_sSubParticlePath);
    }

    return true;
  }

  void Unload(MockMaterialAsset& _rAsset) noexcept override
  {
    _rAsset.m_fRoughness = 0.0f;
    if (m_pCounters != nullptr)
    {
      ++m_pCounters->m_uUnloadCalls;
    }
  }

private:
  LoaderCounters* m_pCounters = nullptr;
  std::string m_sSubParticlePath;
};

} // namespace

TEST_CASE("F1-03 AssetID path normalization, hashing, and handle traits", "[assets][types]")
{
  STATIC_REQUIRE(std::is_same_v<assets::AssetHandle<MockMeshAsset>, scene::MeshHandle>);
  STATIC_REQUIRE(std::is_same_v<assets::AssetHandle<MockMaterialAsset>, scene::MaterialHandle>);
  STATIC_REQUIRE(std::is_same_v<assets::AssetHandle<MockParticleAsset>, scene::ParticleEffectHandle>);
  STATIC_REQUIRE(sizeof(assets::AssetID) == 8);

  REQUIRE(assets::NormalizeAssetPath("") == "");
  REQUIRE(assets::NormalizeAssetPath("///") == "");
  REQUIRE(assets::NormalizeAssetPath("./Meshes\\\\Hero//Model.GLB") == "meshes/hero/model.glb");
  REQUIRE(assets::NormalizeAssetPath("/assets/Materials/PBR.MAT/") == "assets/materials/pbr.mat");

  const assets::AssetID uIdA = assets::HashAssetPath("Meshes\\Hero\\Model.GLB");
  const assets::AssetID uIdB = assets::HashAssetPath("./meshes//hero/model.glb");
  const assets::AssetID uIdC = assets::HashAssetPath("meshes/hero/other.glb");

  REQUIRE(uIdA != assets::kInvalidAssetID);
  REQUIRE(uIdA == uIdB);
  REQUIRE(uIdA != uIdC);
  REQUIRE(assets::HashAssetPath("") == assets::kInvalidAssetID);
  REQUIRE(assets::HashAssetPath("./") == assets::kInvalidAssetID);

  REQUIRE(assets::NormalizeAssetExtension("GLTF") == ".gltf");
  REQUIRE(assets::NormalizeAssetExtension(".FBX") == ".fbx");
  REQUIRE(assets::NormalizeAssetExtension("..psy") == ".psy");
  REQUIRE(assets::NormalizeAssetExtension("") == "");
  REQUIRE(assets::NormalizeAssetExtension(".") == "");
  REQUIRE(assets::NormalizeAssetExtension("a/b") == "");

  REQUIRE(assets::ExtractAssetExtension("v1.0/dir.old/Hero.GLB") == ".glb");
  REQUIRE(assets::ExtractAssetExtension("v1.0/dir.old/no_extension") == "");
  REQUIRE(assets::ExtractAssetExtension("v1.0/.hidden") == "");
  REQUIRE(assets::ExtractAssetExtension("fx/fire.PSY") == ".psy");
}

TEST_CASE("F1-03 Modular extension loader registration for gltf/glb, fbx, obj, mat, psy", "[assets][loaders]")
{
  assets::CAssetManager oManager;
  oManager.SetAssetRoot("D:\\GameData\\Assets\\");
  REQUIRE(std::string(oManager.GetAssetRoot()) == "D:/GameData/Assets");
  REQUIRE(oManager.ResolvePath("./Meshes\\Cube.OBJ") == "D:/GameData/Assets/meshes/cube.obj");

  LoaderCounters oGltfCounters{};
  LoaderCounters oFbxCounters{};
  LoaderCounters oObjCounters{};
  LoaderCounters oMatCounters{};
  LoaderCounters oPsyCounters{};

  // Invalid registrations must fail safely.
  REQUIRE_FALSE(oManager.RegisterLoader<MockMeshAsset>(".gltf", nullptr));
  REQUIRE_FALSE(oManager.RegisterLoader<MockMeshAsset>("", std::make_unique<CMockMeshLoader>(&oObjCounters, 1u)));
  REQUIRE_FALSE(oManager.RegisterLoader<MockMeshAsset>({}, std::make_unique<CMockMeshLoader>(&oObjCounters, 1u)));

  // Register modular loaders for all Fase 1/5 pipeline extensions.
  REQUIRE(oManager.RegisterLoader<MockMeshAsset>(
      {assets::kExtGltf, assets::kExtGlb},
      std::make_unique<CMockMeshLoader>(&oGltfCounters, 128u)));
  REQUIRE(oManager.RegisterLoader<MockMeshAsset>(
      assets::kExtFbx,
      std::make_unique<CMockMeshLoader>(&oFbxCounters, 256u)));
  REQUIRE(oManager.RegisterLoader<MockMeshAsset>(
      assets::kExtObj,
      std::make_unique<CMockMeshLoader>(&oObjCounters, 64u)));
  REQUIRE(oManager.RegisterLoader<MockMaterialAsset>(
      assets::kExtMat,
      std::make_unique<CMockMaterialLoader>(&oMatCounters)));
  REQUIRE(oManager.RegisterLoader<MockParticleAsset>(
      assets::kExtPsy,
      std::make_unique<CMockParticleLoader>(&oPsyCounters)));

  REQUIRE(oManager.RegisteredLoaderExtensionCount() == 6u);
  for (std::string_view sExt : assets::kStandardAssetExtensions)
  {
    REQUIRE(oManager.HasLoaderForExtension(sExt));
  }
  REQUIRE(oManager.HasLoaderForExtension("GLB"));
  REQUIRE(oManager.GetLoaderAssetType(".glb") == assets::AssetType<MockMeshAsset>::Id());
  REQUIRE(oManager.GetLoaderAssetType(".mat") == assets::AssetType<MockMaterialAsset>::Id());
  REQUIRE(oManager.GetLoaderAssetType(".psy") == assets::AssetType<MockParticleAsset>::Id());

  assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
  const scene::MeshHandle hGltf = oManager.Load<MockMeshAsset>("models/helmet.gltf", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hGltf.IsValid());

  const scene::MeshHandle hGlb = oManager.Load<MockMeshAsset>("models/helmet.glb", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hGlb.IsValid());
  REQUIRE(hGlb != hGltf);

  const scene::MeshHandle hFbx = oManager.Load<MockMeshAsset>("models/hero.fbx", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  const scene::MeshHandle hObj = oManager.Load<MockMeshAsset>("models/crate.obj", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  const scene::MaterialHandle hMat = oManager.Load<MockMaterialAsset>("materials/metal.mat", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  const scene::ParticleEffectHandle hPsy = oManager.Load<MockParticleAsset>("vfx/sparks.psy", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);

  REQUIRE(oGltfCounters.m_uLoadCalls == 2u);
  REQUIRE(oFbxCounters.m_uLoadCalls == 1u);
  REQUIRE(oObjCounters.m_uLoadCalls == 1u);
  REQUIRE(oMatCounters.m_uLoadCalls == 1u);
  REQUIRE(oPsyCounters.m_uLoadCalls == 1u);

  const MockMeshAsset* pGltf = oManager.Get(hGltf);
  const MockMeshAsset* pFbx = oManager.Get(hFbx);
  const MockMeshAsset* pObj = oManager.Get(hObj);
  const MockMaterialAsset* pMat = oManager.Get(hMat);
  const MockParticleAsset* pPsy = oManager.Get(hPsy);

  REQUIRE(pGltf != nullptr);
  REQUIRE(pGltf->m_uVertexCount == 128u);
  REQUIRE(pGltf->m_sSourceExtension == ".gltf");
  REQUIRE(pGltf->m_sResolvedPath == "D:/GameData/Assets/models/helmet.gltf");

  REQUIRE(pFbx != nullptr);
  REQUIRE(pFbx->m_uVertexCount == 256u);
  REQUIRE(pObj != nullptr);
  REQUIRE(pObj->m_uVertexCount == 64u);
  REQUIRE(pMat != nullptr);
  REQUIRE(pMat->m_sName == "materials/metal.mat");
  REQUIRE(pPsy != nullptr);
  REQUIRE(pPsy->m_uMaxParticles == 1024u);

  REQUIRE(oManager.LoadedCount<MockMeshAsset>() == 4u);
  REQUIRE(oManager.LoadedCount<MockMaterialAsset>() == 1u);
  REQUIRE(oManager.LoadedCount<MockParticleAsset>() == 1u);
  REQUIRE(oManager.TotalLoadedCount() == 6u);

  // Unregistering an extension prevents new loads for that extension while preserving unload hooks.
  REQUIRE(oManager.UnregisterLoader(".obj"));
  REQUIRE_FALSE(oManager.HasLoaderForExtension(".obj"));
  const scene::MeshHandle hMissing = oManager.Load<MockMeshAsset>("models/new_crate.obj", &eStatus);
  REQUIRE_FALSE(hMissing.IsValid());
  REQUIRE(eStatus == assets::EAssetLoadStatus::LoaderNotFound);

  // Unloading previously loaded ".obj" still invokes its loader Unload() hook safely.
  REQUIRE(oManager.Unload(hObj));
  REQUIRE(oObjCounters.m_uUnloadCalls == 1u);
}

TEST_CASE("F1-03 Handle cache deduplication, generational unload, and error handling", "[assets][cache]")
{
  LoaderCounters oMeshCounters{};
  LoaderCounters oMatCounters{};
  LoaderCounters oPsyCounters{};

  {
    assets::CAssetManager oManager;
    oManager.Reserve<MockMeshAsset>(16u);
    REQUIRE(oManager.IsEmpty());

    REQUIRE(oManager.RegisterLoader<MockMeshAsset>(
        {assets::kExtGltf, assets::kExtGlb},
        std::make_unique<CMockMeshLoader>(&oMeshCounters, 512u)));
    REQUIRE(oManager.RegisterLoader<MockParticleAsset>(
        assets::kExtPsy,
        std::make_unique<CMockParticleLoader>(&oPsyCounters)));
    REQUIRE(oManager.RegisterLoader<MockMaterialAsset>(
        assets::kExtMat,
        std::make_unique<CMockMaterialLoader>(&oMatCounters, "fx/ember.psy")));

    // Load and verify cache hit across differently formatted equivalent paths.
    assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
    const scene::MeshHandle hFirst = oManager.Load<MockMeshAsset>("Meshes\\Character\\Knight.GLB", &eStatus);
    REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
    REQUIRE(hFirst.IsValid());
    REQUIRE(oMeshCounters.m_uLoadCalls == 1u);

    const scene::MeshHandle hCached = oManager.Load<MockMeshAsset>("./meshes//character/knight.glb", &eStatus);
    REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
    REQUIRE(hCached == hFirst);
    REQUIRE(oMeshCounters.m_uLoadCalls == 1u);

    const assets::AssetID uKnightId = assets::HashAssetPath("meshes/character/knight.glb");
    REQUIRE(oManager.IsLoaded(hFirst));
    REQUIRE(oManager.IsLoaded(uKnightId));
    REQUIRE(oManager.GetAssetId(hFirst) == uKnightId);
    REQUIRE(std::string(oManager.GetVirtualPath(hFirst)) == "meshes/character/knight.glb");
    REQUIRE(oManager.FindHandle<MockMeshAsset>(uKnightId) == hFirst);
    REQUIRE(oManager.FindHandle<MockMeshAsset>("MESHES/CHARACTER/KNIGHT.GLB") == hFirst);

    // Type mismatch checks (both cached asset and extension loader mismatch).
    const scene::MaterialHandle hWrongCached =
        oManager.Load<MockMaterialAsset>("meshes/character/knight.glb", &eStatus);
    REQUIRE_FALSE(hWrongCached.IsValid());
    REQUIRE(eStatus == assets::EAssetLoadStatus::TypeMismatch);

    const scene::MaterialHandle hWrongExt =
        oManager.Load<MockMaterialAsset>("meshes/character/other.glb", &eStatus);
    REQUIRE_FALSE(hWrongExt.IsValid());
    REQUIRE(eStatus == assets::EAssetLoadStatus::TypeMismatch);

    // Invalid path and missing loader checks.
    const scene::MeshHandle hEmpty = oManager.Load<MockMeshAsset>("", &eStatus);
    REQUIRE_FALSE(hEmpty.IsValid());
    REQUIRE(eStatus == assets::EAssetLoadStatus::InvalidPath);

    const scene::MeshHandle hUnknown = oManager.Load<MockMeshAsset>("meshes/model.unknown", &eStatus);
    REQUIRE_FALSE(hUnknown.IsValid());
    REQUIRE(eStatus == assets::EAssetLoadStatus::LoaderNotFound);

    // Loader failure does not pollute cache.
    oMeshCounters.m_bFailNextLoad = true;
    const scene::MeshHandle hFailed = oManager.Load<MockMeshAsset>("meshes/broken.glb", &eStatus);
    REQUIRE_FALSE(hFailed.IsValid());
    REQUIRE(eStatus == assets::EAssetLoadStatus::LoadFailed);
    REQUIRE_FALSE(oManager.IsLoaded(assets::HashAssetPath("meshes/broken.glb")));

    // Re-entrant sub-asset loading (.mat loads .psy through AssetLoadContext::m_pAssetManager).
    const scene::MaterialHandle hMat = oManager.Load<MockMaterialAsset>("materials/fire.mat", &eStatus);
    REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
    REQUIRE(hMat.IsValid());
    const MockMaterialAsset* pMat = oManager.Get(hMat);
    REQUIRE(pMat != nullptr);
    REQUIRE(pMat->m_hLinkedEffect.IsValid());
    REQUIRE(oManager.IsLoaded(pMat->m_hLinkedEffect));
    REQUIRE(oPsyCounters.m_uLoadCalls == 1u);

    // Unload by handle invalidates stale handle and recycles slot with bumped generation on reload.
    REQUIRE(oManager.Unload(hFirst));
    REQUIRE(oMeshCounters.m_uUnloadCalls == 1u);
    REQUIRE_FALSE(oManager.Unload(hFirst)); // double unload rejected
    REQUIRE_FALSE(oManager.IsLoaded(hFirst));
    REQUIRE_FALSE(oManager.IsLoaded(uKnightId));
    REQUIRE(oManager.Get(hFirst) == nullptr);
    REQUIRE(oManager.GetAssetId(hFirst) == assets::kInvalidAssetID);
    REQUIRE(oManager.GetVirtualPath(hFirst).empty());

    const scene::MeshHandle hReloaded = oManager.Load<MockMeshAsset>("meshes/character/knight.glb", &eStatus);
    REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
    REQUIRE(hReloaded.IsValid());
    REQUIRE(hReloaded.Index() == hFirst.Index());
    REQUIRE(hReloaded.Generation() != hFirst.Generation());
    REQUIRE(oManager.Get(hFirst) == nullptr);
    REQUIRE(oManager.Get(hReloaded) != nullptr);

    // Unload by AssetID works across concrete types without knowing TAsset at call site.
    REQUIRE(oManager.UnloadById(assets::HashAssetPath("materials/fire.mat")));
    REQUIRE(oMatCounters.m_uUnloadCalls == 1u);
    REQUIRE_FALSE(oManager.IsLoaded(hMat));
    REQUIRE(oManager.Get(hMat) == nullptr);

    // Remaining assets (reloaded mesh + sub-loaded particle) will be unloaded cleanly in destructor.
    REQUIRE(oManager.TotalLoadedCount() == 2u);
  }

  // Destructor must have invoked Unload() for all remaining live assets.
  REQUIRE(oMeshCounters.m_uUnloadCalls == 2u);
  REQUIRE(oMatCounters.m_uUnloadCalls == 1u);
  REQUIRE(oPsyCounters.m_uUnloadCalls == 1u);
}
