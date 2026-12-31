#include "psy/PsyRenderPass.h"

#include <algorithm>
#include <cstring>

namespace psy
{

namespace
{

void SetError(std::string* _pOutError, const std::string& _rsMessage)
{
  if (_pOutError != nullptr)
  {
    *_pOutError = _rsMessage;
  }
}

[[nodiscard]] constexpr uint32_t AlignUpU32(uint32_t _uValue, uint32_t _uAlignment) noexcept
{
  return (_uValue + (_uAlignment - 1u)) & ~(_uAlignment - 1u);
}

[[nodiscard]] render::PipelineDesc3D MakePsySpritePipelineDesc(
    render::Shader _oShader,
    render::BlendMode _eBlendMode,
    bool _bDepthWrite,
    render::CullMode _eCullMode) noexcept
{
  render::PipelineDesc3D oDesc{};
  oDesc.shader = _oShader;
  // Pure Vertex Pulling: zero vertex buffer attributes; geometry pulled from SSBO slot 0.
  oDesc.vertexStride = 0u;
  oDesc.attributeCount = 0u;
  oDesc.depth = {
      render::DepthFormat::D32Float,
      true,
      _bDepthWrite,
      render::CompareOp::GreaterOrEqual};
  oDesc.raster = {_eCullMode, false, _eBlendMode, 0.0f, 0.0f, 0.0f};
  oDesc.topology = render::PrimitiveTopology::TriangleList;
  oDesc.hasColorAttachment = true;
  return oDesc;
}

[[nodiscard]] render::PipelineDesc3D MakePsyMeshPipelineDesc(
    render::Shader _oShader,
    render::BlendMode _eBlendMode,
    bool _bDepthWrite,
    render::CullMode _eCullMode) noexcept
{
  render::PipelineDesc3D oDesc{};
  oDesc.shader = _oShader;
  oDesc.vertexStride = static_cast<uint32_t>(sizeof(assets::MeshVertex));
  oDesc.attributeCount = 4u;
  oDesc.attributes[0] = {
      0u,
      render::VertexFormat::Float3,
      static_cast<uint32_t>(offsetof(assets::MeshVertex, m_v3Position))};
  oDesc.attributes[1] = {
      1u,
      render::VertexFormat::Float3,
      static_cast<uint32_t>(offsetof(assets::MeshVertex, m_v3Normal))};
  oDesc.attributes[2] = {
      2u,
      render::VertexFormat::Float2,
      static_cast<uint32_t>(offsetof(assets::MeshVertex, m_v2Uv))};
  oDesc.attributes[3] = {
      3u,
      render::VertexFormat::Float4,
      static_cast<uint32_t>(offsetof(assets::MeshVertex, m_v4Tangent))};
  oDesc.depth = {
      render::DepthFormat::D32Float,
      true,
      _bDepthWrite,
      render::CompareOp::GreaterOrEqual};
  oDesc.raster = {_eCullMode, false, _eBlendMode, 0.0f, 0.0f, 0.0f};
  oDesc.topology = render::PrimitiveTopology::TriangleList;
  oDesc.hasColorAttachment = true;
  return oDesc;
}

[[nodiscard]] assets::MeshAsset MakeFallbackUnitCubeMeshAsset()
{
  assets::MeshAsset oMesh;
  constexpr float kH = 0.5f;
  struct SFaceDef
  {
    core::math::Vec3 m_v3N;
    core::math::Vec3 m_v3T;
    core::math::Vec3 m_av3P[4];
  };
  const SFaceDef aFaces[6] = {
      // +Z
      {{0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {{-kH, -kH, kH}, {kH, -kH, kH}, {kH, kH, kH}, {-kH, kH, kH}}},
      // -Z
      {{0.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 0.0f}, {{kH, -kH, -kH}, {-kH, -kH, -kH}, {-kH, kH, -kH}, {kH, kH, -kH}}},
      // +X
      {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {{kH, -kH, kH}, {kH, -kH, -kH}, {kH, kH, -kH}, {kH, kH, kH}}},
      // -X
      {{-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {{-kH, -kH, -kH}, {-kH, -kH, kH}, {-kH, kH, kH}, {-kH, kH, -kH}}},
      // +Y
      {{0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {{-kH, kH, kH}, {kH, kH, kH}, {kH, kH, -kH}, {-kH, kH, -kH}}},
      // -Y
      {{0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {{-kH, -kH, -kH}, {kH, -kH, -kH}, {kH, -kH, kH}, {-kH, -kH, kH}}},
  };

  oMesh.m_vctVertices.reserve(24u);
  oMesh.m_vctIndices.reserve(36u);
  const core::math::Vec2 av2Uvs[4] = {{0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f}};
  for (uint32_t uFace = 0u; uFace < 6u; ++uFace)
  {
    const uint32_t uBase = static_cast<uint32_t>(oMesh.m_vctVertices.size());
    for (uint32_t uCorner = 0u; uCorner < 4u; ++uCorner)
    {
      assets::MeshVertex oV{};
      oV.m_v3Position = aFaces[uFace].m_av3P[uCorner];
      oV.m_v3Normal = aFaces[uFace].m_v3N;
      oV.m_v2Uv = av2Uvs[uCorner];
      oV.m_v4Tangent = core::math::Vec4(aFaces[uFace].m_v3T.m_fX, aFaces[uFace].m_v3T.m_fY, aFaces[uFace].m_v3T.m_fZ, 1.0f);
      oMesh.m_vctVertices.push_back(oV);
    }
    oMesh.m_vctIndices.push_back(uBase + 0u);
    oMesh.m_vctIndices.push_back(uBase + 1u);
    oMesh.m_vctIndices.push_back(uBase + 2u);
    oMesh.m_vctIndices.push_back(uBase + 0u);
    oMesh.m_vctIndices.push_back(uBase + 2u);
    oMesh.m_vctIndices.push_back(uBase + 3u);
  }
  assets::MeshSubmesh oSub{};
  oSub.m_uFirstIndex = 0u;
  oSub.m_uIndexCount = 36u;
  oSub.m_uBaseVertex = 0u;
  oSub.m_uMaterialSlot = 0u;
  oMesh.m_vctSubmeshes.push_back(oSub);
  return oMesh;
}

[[nodiscard]] float ComputeMeshBatchCentroidDistSq(
    const SGpuParticleMeshInstanceData* _pInstances,
    uint32_t _uCount,
    const core::math::Vec3& _rv3CameraPos) noexcept
{
  if ((_pInstances == nullptr) || (_uCount == 0u))
  {
    return 0.0f;
  }
  core::math::Vec3 v3Sum = core::math::Vec3::Zero();
  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    v3Sum.m_fX += _pInstances[uIdx].m_v4ModelRow0.m_fW;
    v3Sum.m_fY += _pInstances[uIdx].m_v4ModelRow1.m_fW;
    v3Sum.m_fZ += _pInstances[uIdx].m_v4ModelRow2.m_fW;
  }
  const core::math::Vec3 v3Centroid = v3Sum * (1.0f / static_cast<float>(_uCount));
  return (v3Centroid - _rv3CameraPos).LengthSquared();
}

[[nodiscard]] float ComputeRibbonBatchCentroidDistSq(
    const SGpuParticleRibbonNodeData* _pNodes,
    uint32_t _uCount,
    const core::math::Vec3& _rv3CameraPos) noexcept
{
  if ((_pNodes == nullptr) || (_uCount == 0u))
  {
    return 0.0f;
  }
  core::math::Vec3 v3Sum = core::math::Vec3::Zero();
  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    const core::math::Vec4& rv4Pos = _pNodes[uIdx].m_v4PositionAndWidth;
    v3Sum.m_fX += rv4Pos.m_fX;
    v3Sum.m_fY += rv4Pos.m_fY;
    v3Sum.m_fZ += rv4Pos.m_fZ;
  }
  const core::math::Vec3 v3Centroid = v3Sum * (1.0f / static_cast<float>(_uCount));
  return (v3Centroid - _rv3CameraPos).LengthSquared();
}

[[nodiscard]] render::ETextureFormat ResolveRenderTextureFormat(
    assets::ETexturePixelFormat _ePixelFormat,
    bool _bSrgb) noexcept
{
  switch (_ePixelFormat)
  {
    case assets::ETexturePixelFormat::RGBA8:
      return _bSrgb ? render::ETextureFormat::RGBA8Srgb : render::ETextureFormat::RGBA8Unorm;
    case assets::ETexturePixelFormat::BC7:
      return _bSrgb ? render::ETextureFormat::BC7Srgb : render::ETextureFormat::BC7Unorm;
    case assets::ETexturePixelFormat::ASTC_4x4:
      return _bSrgb ? render::ETextureFormat::ASTC_4x4_Srgb : render::ETextureFormat::ASTC_4x4_Unorm;
    case assets::ETexturePixelFormat::ASTC_6x6:
      return _bSrgb ? render::ETextureFormat::ASTC_6x6_Srgb : render::ETextureFormat::ASTC_6x6_Unorm;
    case assets::ETexturePixelFormat::ASTC_8x8:
      return _bSrgb ? render::ETextureFormat::ASTC_8x8_Srgb : render::ETextureFormat::ASTC_8x8_Unorm;
  }
  return _bSrgb ? render::ETextureFormat::RGBA8Srgb : render::ETextureFormat::RGBA8Unorm;
}

[[nodiscard]] render::Texture UploadTextureAsset(
    render::IRenderDevice& _roDevice,
    const assets::TextureAsset& _roAsset,
    bool _bSrgbOverride)
{
  if (!_roAsset.IsValid())
  {
    return {};
  }

  std::vector<render::TextureMipData> vctMips;
  vctMips.reserve(_roAsset.m_vctMipLevels.size());
  for (const assets::TextureMipLevel& roLevel : _roAsset.m_vctMipLevels)
  {
    render::TextureMipData oMip{};
    oMip.width = static_cast<int>(roLevel.m_uWidth);
    oMip.height = static_cast<int>(roLevel.m_uHeight);
    oMip.pRgba = roLevel.m_vctRgba.data();
    oMip.uByteSize = roLevel.m_vctRgba.size();
    vctMips.push_back(oMip);
  }

  render::TextureUploadDesc oDesc{};
  oDesc.width = static_cast<int>(_roAsset.m_uWidth);
  oDesc.height = static_cast<int>(_roAsset.m_uHeight);
  oDesc.srgb = _bSrgbOverride;
  oDesc.format = ResolveRenderTextureFormat(_roAsset.m_ePixelFormat, _bSrgbOverride);
  oDesc.mipCount = static_cast<uint32_t>(vctMips.size());
  oDesc.pMips = vctMips.data();

  return _roDevice.CreateTextureWithMips(oDesc);
}

[[nodiscard]] uint32_t ClampIndexCountPerSprite(uint32_t _uCount) noexcept
{
  if (_uCount == 0u)
  {
    return kPsyQuadIndexCount;
  }
  return std::clamp(_uCount, 3u, kPsyMaxCutoutIndexCount);
}

[[nodiscard]] float ComputeBatchCentroidDistSq(
    const SGpuParticleRenderData* _pParticles,
    uint32_t _uCount,
    const core::math::Vec3& _rv3CameraPos) noexcept
{
  if ((_pParticles == nullptr) || (_uCount == 0u))
  {
    return 0.0f;
  }
  core::math::Vec3 v3Sum = core::math::Vec3::Zero();
  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    const core::math::Vec4& rv4Pos = _pParticles[uIdx].m_v4PositionAndRoll;
    v3Sum.m_fX += rv4Pos.m_fX;
    v3Sum.m_fY += rv4Pos.m_fY;
    v3Sum.m_fZ += rv4Pos.m_fZ;
  }
  const float fInvCount = 1.0f / static_cast<float>(_uCount);
  const core::math::Vec3 v3Centroid = v3Sum * fInvCount;
  return (v3Centroid - _rv3CameraPos).LengthSquared();
}

} // namespace

bool CPsyRenderPass::Initialize(
    render::IRenderDevice& _roDevice,
    render::Backend _eBackend,
    const SPsyRenderPassConfig& _roConfig,
    std::string* _pOutError)
{
  Shutdown(_roDevice);
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }

  m_oConfig.m_uMaxParticlesPerFrame = std::max(1u, _roConfig.m_uMaxParticlesPerFrame);
  m_oConfig.m_uMaxBatchesPerFrame = std::max(1u, _roConfig.m_uMaxBatchesPerFrame);
  m_oConfig.m_bEnableSoftParticles = _roConfig.m_bEnableSoftParticles;

  if (_eBackend == render::Backend::Metal)
  {
    m_oSpriteShader =
        _roDevice.LoadShader("assets/shaders/psy_particle.metal", "assets/shaders/psy_particle.metal");
    m_oMeshShader =
        _roDevice.LoadShader("assets/shaders/psy_mesh.metal", "assets/shaders/psy_mesh.metal");
    m_oRibbonShader =
        _roDevice.LoadShader("assets/shaders/psy_ribbon.metal", "assets/shaders/psy_ribbon.metal");
  }
  else
  {
    m_oSpriteShader =
        _roDevice.LoadShader("shaders/psy_particle.vert.spv", "shaders/psy_particle.frag.spv");
    m_oMeshShader =
        _roDevice.LoadShader("shaders/psy_mesh.vert.spv", "shaders/psy_mesh.frag.spv");
    m_oRibbonShader =
        _roDevice.LoadShader("shaders/psy_ribbon.vert.spv", "shaders/psy_ribbon.frag.spv");
  }

  if (!m_oSpriteShader || !m_oMeshShader || !m_oRibbonShader)
  {
    SetError(_pOutError, "CPsyRenderPass failed to load psy_particle, psy_mesh, or psy_ribbon shader.");
    Shutdown(_roDevice);
    return false;
  }

  // Pre-warm all 15 PSO variants up front (5 Sprite Vertex-Pulling + 5 Mesh Instanced + 5 Ribbon Vertex-Pulling).
  m_aoPipelines[static_cast<size_t>(EPipelineVariant::OpaqueBackCull)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oSpriteShader, render::BlendMode::Opaque, true, render::CullMode::Back));
  m_aoPipelines[static_cast<size_t>(EPipelineVariant::OpaqueDoubleSided)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oSpriteShader, render::BlendMode::Opaque, true, render::CullMode::None));
  m_aoPipelines[static_cast<size_t>(EPipelineVariant::TransparentAlphaBlend)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oSpriteShader, render::BlendMode::Alpha, false, render::CullMode::None));
  m_aoPipelines[static_cast<size_t>(EPipelineVariant::TransparentAdditive)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oSpriteShader, render::BlendMode::Additive, false, render::CullMode::None));
  m_aoPipelines[static_cast<size_t>(EPipelineVariant::TransparentPremultiplied)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(
          m_oSpriteShader,
          render::BlendMode::PremultipliedAlpha,
          false,
          render::CullMode::None));

  m_aoMeshPipelines[static_cast<size_t>(EPipelineVariant::OpaqueBackCull)] = _roDevice.CreatePipeline3D(
      MakePsyMeshPipelineDesc(m_oMeshShader, render::BlendMode::Opaque, true, render::CullMode::Back));
  m_aoMeshPipelines[static_cast<size_t>(EPipelineVariant::OpaqueDoubleSided)] = _roDevice.CreatePipeline3D(
      MakePsyMeshPipelineDesc(m_oMeshShader, render::BlendMode::Opaque, true, render::CullMode::None));
  m_aoMeshPipelines[static_cast<size_t>(EPipelineVariant::TransparentAlphaBlend)] = _roDevice.CreatePipeline3D(
      MakePsyMeshPipelineDesc(m_oMeshShader, render::BlendMode::Alpha, false, render::CullMode::None));
  m_aoMeshPipelines[static_cast<size_t>(EPipelineVariant::TransparentAdditive)] = _roDevice.CreatePipeline3D(
      MakePsyMeshPipelineDesc(m_oMeshShader, render::BlendMode::Additive, false, render::CullMode::None));
  m_aoMeshPipelines[static_cast<size_t>(EPipelineVariant::TransparentPremultiplied)] = _roDevice.CreatePipeline3D(
      MakePsyMeshPipelineDesc(
          m_oMeshShader,
          render::BlendMode::PremultipliedAlpha,
          false,
          render::CullMode::None));

  m_aoRibbonPipelines[static_cast<size_t>(EPipelineVariant::OpaqueBackCull)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oRibbonShader, render::BlendMode::Opaque, true, render::CullMode::Back));
  m_aoRibbonPipelines[static_cast<size_t>(EPipelineVariant::OpaqueDoubleSided)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oRibbonShader, render::BlendMode::Opaque, true, render::CullMode::None));
  m_aoRibbonPipelines[static_cast<size_t>(EPipelineVariant::TransparentAlphaBlend)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oRibbonShader, render::BlendMode::Alpha, false, render::CullMode::None));
  m_aoRibbonPipelines[static_cast<size_t>(EPipelineVariant::TransparentAdditive)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oRibbonShader, render::BlendMode::Additive, false, render::CullMode::None));
  m_aoRibbonPipelines[static_cast<size_t>(EPipelineVariant::TransparentPremultiplied)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(
          m_oRibbonShader,
          render::BlendMode::PremultipliedAlpha,
          false,
          render::CullMode::None));

  if (!AreAllPipelinesValid())
  {
    SetError(_pOutError, "CPsyRenderPass failed to create one or more 3D particle pipelines.");
    Shutdown(_roDevice);
    return false;
  }

  // Persistently-mapped ring SSBO sized for Opaque + Transparent sprite passes.
  const uint32_t uPayloadBytes =
      m_oConfig.m_uMaxParticlesPerFrame * static_cast<uint32_t>(sizeof(SGpuParticleRenderData));
  render::BufferDesc oRingDesc{};
  oRingDesc.size = AlignUpU32(uPayloadBytes, render::kRingMinAlignment) + render::kRingMinAlignment;
  oRingDesc.usage = render::BufferUsage::Storage;
  oRingDesc.ring = true;
  m_oParticleRingBuffer = _roDevice.CreateBuffer(oRingDesc);
  if (!m_oParticleRingBuffer)
  {
    SetError(_pOutError, "CPsyRenderPass failed to allocate persistently-mapped particle ring SSBO.");
    Shutdown(_roDevice);
    return false;
  }

  // Persistently-mapped ring SSBO for F6-03c convex cutout polygon table (slot 1, 80B/entry).
  const uint32_t uCutoutPayloadBytes =
      (m_oConfig.m_uMaxBatchesPerFrame + 1u) * static_cast<uint32_t>(sizeof(SGpuParticleCutout));
  const uint32_t uAlignedCutoutBytes = AlignUpU32(uCutoutPayloadBytes, render::kRingMinAlignment);
  render::BufferDesc oCutoutDesc{};
  oCutoutDesc.size = uAlignedCutoutBytes * 2u;
  oCutoutDesc.usage = render::BufferUsage::Storage;
  oCutoutDesc.ring = true;
  m_oCutoutRingBuffer = _roDevice.CreateBuffer(oCutoutDesc);
  if (!m_oCutoutRingBuffer)
  {
    SetError(_pOutError, "CPsyRenderPass failed to allocate persistently-mapped cutout ring SSBO.");
    Shutdown(_roDevice);
    return false;
  }

  // Persistently-mapped ring SSBO for F3-02 global scene lighting (slot 2, 1 directional + 64 point lights).
  const uint32_t uAlignedLightBytes =
      AlignUpU32(static_cast<uint32_t>(sizeof(render::SGpuLightSceneData)), render::kRingMinAlignment);
  render::BufferDesc oLightDesc{};
  oLightDesc.size = uAlignedLightBytes * 2u;
  oLightDesc.usage = render::BufferUsage::Storage;
  oLightDesc.ring = true;
  m_oLightBuffer = _roDevice.CreateBuffer(oLightDesc);
  if (!m_oLightBuffer)
  {
    SetError(_pOutError, "CPsyRenderPass failed to allocate persistently-mapped light scene ring SSBO.");
    Shutdown(_roDevice);
    return false;
  }

  // Persistently-mapped ring SSBO for F6-03d hardware-instanced Mesh particles (96B/instance).
  const uint32_t uMeshPayloadBytes =
      m_oConfig.m_uMaxParticlesPerFrame * static_cast<uint32_t>(sizeof(SGpuParticleMeshInstanceData));
  render::BufferDesc oMeshRingDesc{};
  oMeshRingDesc.size = AlignUpU32(uMeshPayloadBytes, render::kRingMinAlignment) + render::kRingMinAlignment;
  oMeshRingDesc.usage = render::BufferUsage::Storage;
  oMeshRingDesc.ring = true;
  m_oMeshInstanceRingBuffer = _roDevice.CreateBuffer(oMeshRingDesc);
  if (!m_oMeshInstanceRingBuffer)
  {
    SetError(_pOutError, "CPsyRenderPass failed to allocate persistently-mapped mesh instance ring SSBO.");
    Shutdown(_roDevice);
    return false;
  }

  // Persistently-mapped ring SSBO for F6-03d Vertex-Pulled Ribbon nodes (96B/node).
  const uint32_t uRibbonPayloadBytes =
      m_oConfig.m_uMaxParticlesPerFrame * static_cast<uint32_t>(sizeof(SGpuParticleRibbonNodeData));
  render::BufferDesc oRibbonRingDesc{};
  oRibbonRingDesc.size = AlignUpU32(uRibbonPayloadBytes, render::kRingMinAlignment) + render::kRingMinAlignment;
  oRibbonRingDesc.usage = render::BufferUsage::Storage;
  oRibbonRingDesc.ring = true;
  m_oRibbonNodeRingBuffer = _roDevice.CreateBuffer(oRibbonRingDesc);
  if (!m_oRibbonNodeRingBuffer)
  {
    SetError(_pOutError, "CPsyRenderPass failed to allocate persistently-mapped ribbon node ring SSBO.");
    Shutdown(_roDevice);
    return false;
  }

  // Built-in unit cube fallback mesh for RenderModule:Mesh when no external MeshAsset is bound.
  {
    const assets::MeshAsset oCube = MakeFallbackUnitCubeMeshAsset();
    render::BufferDesc oVbDesc{};
    oVbDesc.size = static_cast<uint32_t>(oCube.m_vctVertices.size() * sizeof(assets::MeshVertex));
    oVbDesc.usage = render::BufferUsage::Vertex;
    oVbDesc.ring = false;
    oVbDesc.initialData = oCube.m_vctVertices.data();

    render::BufferDesc oIbDesc{};
    oIbDesc.size = static_cast<uint32_t>(oCube.m_vctIndices.size() * sizeof(uint32_t));
    oIbDesc.usage = render::BufferUsage::Index;
    oIbDesc.ring = false;
    oIbDesc.initialData = oCube.m_vctIndices.data();

    m_oFallbackMesh.m_oVertexBuffer = _roDevice.CreateBuffer(oVbDesc);
    m_oFallbackMesh.m_oIndexBuffer = _roDevice.CreateBuffer(oIbDesc);
    m_oFallbackMesh.m_uIndexCount = static_cast<uint32_t>(oCube.m_vctIndices.size());
    m_oFallbackMesh.m_vctSubmeshes = oCube.m_vctSubmeshes;
    if (!m_oFallbackMesh.m_oVertexBuffer || !m_oFallbackMesh.m_oIndexBuffer)
    {
      SetError(_pOutError, "CPsyRenderPass failed to allocate fallback unit cube mesh buffers.");
      Shutdown(_roDevice);
      return false;
    }
  }

  // 1x1 white fallback texture for untextured sprites, meshes, or ribbons.
  m_oFallbackWhite = _roDevice.CreateTexture(render::ImageData{1, 1, {255u, 255u, 255u, 255u}});
  if (!m_oFallbackWhite)
  {
    SetError(_pOutError, "CPsyRenderPass failed to create 1x1 white fallback texture.");
    Shutdown(_roDevice);
    return false;
  }

  // Pre-reserve CPU staging & scratch buffers once so per-frame Submit/Sort/Execute performs zero heap allocations.
  m_vctOpaqueParticles.reserve(m_oConfig.m_uMaxParticlesPerFrame);
  m_vctTransparentParticles.reserve(m_oConfig.m_uMaxParticlesPerFrame);
  m_vctOpaqueMeshInstances.reserve(m_oConfig.m_uMaxParticlesPerFrame);
  m_vctTransparentMeshInstances.reserve(m_oConfig.m_uMaxParticlesPerFrame);
  m_vctOpaqueRibbonNodes.reserve(m_oConfig.m_uMaxParticlesPerFrame);
  m_vctTransparentRibbonNodes.reserve(m_oConfig.m_uMaxParticlesPerFrame);
  m_vctOpaqueBatches.reserve(m_oConfig.m_uMaxBatchesPerFrame);
  m_vctTransparentBatches.reserve(m_oConfig.m_uMaxBatchesPerFrame);
  m_vctFrameCutouts.reserve(m_oConfig.m_uMaxBatchesPerFrame + 1u);
  m_vctSortScratch.reserve(m_oConfig.m_uMaxParticlesPerFrame);
  m_vctFrameCutouts.push_back(MakeDefaultQuadGpuCutout());
  m_uNextSubmitOrder = 0u;

  m_oFrameAccumStats = {};
  m_oLastFrameStats = {};
  m_bInitialized = true;
  return true;
}

void CPsyRenderPass::Shutdown(render::IRenderDevice& _roDevice)
{
  for (render::Pipeline3D& roPipe : m_aoPipelines)
  {
    if (roPipe)
    {
      _roDevice.DestroyPipeline3D(roPipe);
    }
    roPipe = {};
  }
  for (render::Pipeline3D& roPipe : m_aoMeshPipelines)
  {
    if (roPipe)
    {
      _roDevice.DestroyPipeline3D(roPipe);
    }
    roPipe = {};
  }
  for (render::Pipeline3D& roPipe : m_aoRibbonPipelines)
  {
    if (roPipe)
    {
      _roDevice.DestroyPipeline3D(roPipe);
    }
    roPipe = {};
  }

  for (const render::Texture& roTex : m_vctOwnedTextures)
  {
    if (roTex)
    {
      _roDevice.DestroyTexture(roTex);
    }
  }
  m_vctOwnedTextures.clear();
  m_dctTextureCache.clear();

  for (auto& roPair : m_dctMeshCache)
  {
    if (roPair.second.m_oVertexBuffer)
    {
      _roDevice.DestroyBuffer(roPair.second.m_oVertexBuffer);
    }
    if (roPair.second.m_oIndexBuffer)
    {
      _roDevice.DestroyBuffer(roPair.second.m_oIndexBuffer);
    }
  }
  m_dctMeshCache.clear();

  if (m_oFallbackMesh.m_oVertexBuffer)
  {
    _roDevice.DestroyBuffer(m_oFallbackMesh.m_oVertexBuffer);
    m_oFallbackMesh.m_oVertexBuffer = {};
  }
  if (m_oFallbackMesh.m_oIndexBuffer)
  {
    _roDevice.DestroyBuffer(m_oFallbackMesh.m_oIndexBuffer);
    m_oFallbackMesh.m_oIndexBuffer = {};
  }
  m_oFallbackMesh.m_uIndexCount = 0u;
  m_oFallbackMesh.m_vctSubmeshes.clear();

  if (m_oFallbackWhite)
  {
    _roDevice.DestroyTexture(m_oFallbackWhite);
    m_oFallbackWhite = {};
  }
  if (m_oRibbonNodeRingBuffer)
  {
    _roDevice.DestroyBuffer(m_oRibbonNodeRingBuffer);
    m_oRibbonNodeRingBuffer = {};
  }
  if (m_oMeshInstanceRingBuffer)
  {
    _roDevice.DestroyBuffer(m_oMeshInstanceRingBuffer);
    m_oMeshInstanceRingBuffer = {};
  }
  if (m_oLightBuffer)
  {
    _roDevice.DestroyBuffer(m_oLightBuffer);
    m_oLightBuffer = {};
  }
  if (m_oCutoutRingBuffer)
  {
    _roDevice.DestroyBuffer(m_oCutoutRingBuffer);
    m_oCutoutRingBuffer = {};
  }
  if (m_oParticleRingBuffer)
  {
    _roDevice.DestroyBuffer(m_oParticleRingBuffer);
    m_oParticleRingBuffer = {};
  }
  m_oExternalLightRange = {};
  m_bHasExternalLightRange = false;
  if (m_oRibbonShader)
  {
    _roDevice.DestroyShader(m_oRibbonShader);
    m_oRibbonShader = {};
  }
  if (m_oMeshShader)
  {
    _roDevice.DestroyShader(m_oMeshShader);
    m_oMeshShader = {};
  }
  if (m_oSpriteShader)
  {
    _roDevice.DestroyShader(m_oSpriteShader);
    m_oSpriteShader = {};
  }

  m_vctOpaqueParticles.clear();
  m_vctTransparentParticles.clear();
  m_vctOpaqueMeshInstances.clear();
  m_vctTransparentMeshInstances.clear();
  m_vctOpaqueRibbonNodes.clear();
  m_vctTransparentRibbonNodes.clear();
  m_vctOpaqueBatches.clear();
  m_vctTransparentBatches.clear();
  m_vctFrameCutouts.clear();
  m_vctSortScratch.clear();
  m_uNextSubmitOrder = 0u;
  m_oFrameAccumStats = {};
  m_oLastFrameStats = {};
  m_bInitialized = false;
}

bool CPsyRenderPass::PrewarmAsset(
    render::IRenderDevice& _roDevice,
    const CParticleSystemAsset& _roAsset,
    const assets::CAssetManager* _pAssetManager,
    std::string* _pOutError)
{
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }
  if (!m_bInitialized)
  {
    SetError(_pOutError, "CPsyRenderPass::PrewarmAsset called before Initialize().");
    return false;
  }

  const uint32_t uSetCount = _roAsset.GetSetCount();
  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const SParticleSetAssetDesc* pSet = _roAsset.GetSet(uSetIdx);
    if (pSet == nullptr)
    {
      continue;
    }

    for (const SParticleRenderBinding& roBinding : pSet->m_vctRenderPackers)
    {
      if (const SPsySpriteRenderModuleDesc* pSpriteDesc = TryGetSpriteRenderModuleDesc(roBinding))
      {
        (void)ResolveTextureById(
            _roDevice,
            pSpriteDesc->m_uTextureAssetId,
            pSpriteDesc->m_bSrgbTexture,
            _pAssetManager);
      }
      else if (const SPsyMeshRenderModuleDesc* pMeshDesc = TryGetMeshRenderModuleDesc(roBinding))
      {
        (void)ResolveMeshById(_roDevice, pMeshDesc->m_uMeshAssetId, _pAssetManager);
        (void)ResolveTextureById(
            _roDevice,
            pMeshDesc->m_uTextureAssetId,
            pMeshDesc->m_bSrgbTexture,
            _pAssetManager);
      }
      else if (const SPsyRibbonRenderModuleDesc* pRibbonDesc = TryGetRibbonRenderModuleDesc(roBinding))
      {
        (void)ResolveTextureById(
            _roDevice,
            pRibbonDesc->m_uTextureAssetId,
            pRibbonDesc->m_bSrgbTexture,
            _pAssetManager);
      }
    }
  }

  return true;
}

void CPsyRenderPass::BeginPass(const SPsyCameraViewDesc& _roCameraView) noexcept
{
  m_oCameraView = _roCameraView;
  m_vctOpaqueParticles.clear();
  m_vctTransparentParticles.clear();
  m_vctOpaqueMeshInstances.clear();
  m_vctTransparentMeshInstances.clear();
  m_vctOpaqueRibbonNodes.clear();
  m_vctTransparentRibbonNodes.clear();
  m_vctOpaqueBatches.clear();
  m_vctTransparentBatches.clear();
  m_vctSortScratch.clear();
  m_vctFrameCutouts.clear();
  if (m_vctFrameCutouts.capacity() > 0u)
  {
    m_vctFrameCutouts.push_back(MakeDefaultQuadGpuCutout());
  }
  m_uNextSubmitOrder = 0u;
  m_oFrameAccumStats = {};
}

uint16_t CPsyRenderPass::RegisterFrameCutout(const SPsyCutoutPolygon& _roCutout) noexcept
{
  if (!_roCutout.IsCustom())
  {
    return 0u;
  }
  if ((m_vctFrameCutouts.size() >= m_vctFrameCutouts.capacity()) ||
      (m_vctFrameCutouts.size() >= 65535u))
  {
    return 0u;
  }
  const uint16_t uIndex = static_cast<uint16_t>(m_vctFrameCutouts.size());
  m_vctFrameCutouts.push_back(MakeGpuParticleCutout(_roCutout));
  return uIndex;
}

uint32_t CPsyRenderPass::SubmitInstance(
    render::IRenderDevice& _roDevice,
    const CParticleSystemInstance& _roInstance,
    const assets::CAssetManager* _pAssetManager)
{
  if (!m_bInitialized || !_roInstance.IsInitialized() || _roInstance.IsStopped())
  {
    return 0u;
  }

  const CParticleSystemAsset* pAsset = _roInstance.GetAsset();
  if (pAsset == nullptr)
  {
    return 0u;
  }

  uint32_t uTotalSubmitted = 0u;
  const uint32_t uSetCount = _roInstance.GetSetCount();
  const core::math::Mat4& rm4World = _roInstance.GetWorldTransform();

  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const SParticleSetAssetDesc* pSetDesc = pAsset->GetSet(uSetIdx);
    const SParticleSetRuntimeState* pSetState = _roInstance.GetSetState(uSetIdx);
    if ((pSetDesc == nullptr) || (pSetState == nullptr))
    {
      continue;
    }

    const uint32_t uAliveInSet = pSetState->m_oStorage.AliveCount();
    if (uAliveInSet == 0u)
    {
      continue;
    }

    const SActiveSpans oSpans = pSetState->m_oStorage.GetActiveSpans();
    if (oSpans.IsEmpty())
    {
      continue;
    }

    const ESimulationSpace eSimSpace = pAsset->ResolveSetSimulationSpace(uSetIdx);

    // Support 1..N RenderModules (Sprite, Mesh, Ribbon) simultaneously on the same ParticleSet.
    for (const SParticleRenderBinding& roBinding : pSetDesc->m_vctRenderPackers)
    {
      const uint32_t uUsedBatches =
          static_cast<uint32_t>(m_vctOpaqueBatches.size() + m_vctTransparentBatches.size());
      if (uUsedBatches >= m_oConfig.m_uMaxBatchesPerFrame)
      {
        m_oFrameAccumStats.m_uDroppedParticleCount += uAliveInSet;
        continue;
      }

      if (const SPsySpriteRenderModuleDesc* pSpriteDesc = TryGetSpriteRenderModuleDesc(roBinding))
      {
        const uint32_t uUsedParticles =
            static_cast<uint32_t>(m_vctOpaqueParticles.size() + m_vctTransparentParticles.size());
        if (uUsedParticles >= m_oConfig.m_uMaxParticlesPerFrame)
        {
          m_oFrameAccumStats.m_uDroppedParticleCount += uAliveInSet;
          continue;
        }

        render::Texture oResolvedTex = m_oFallbackWhite;
        uint32_t uBindlessTexIdx = m_oFallbackWhite.bindlessIndex;
        if (pSpriteDesc->m_uTextureBindlessIndex != render::kInvalidBindlessIndex)
        {
          uBindlessTexIdx = pSpriteDesc->m_uTextureBindlessIndex;
        }
        else
        {
          oResolvedTex = ResolveTextureById(
              _roDevice,
              pSpriteDesc->m_uTextureAssetId,
              pSpriteDesc->m_bSrgbTexture,
              _pAssetManager);
          if (oResolvedTex)
          {
            uBindlessTexIdx = (oResolvedTex.bindlessIndex != render::kInvalidBindlessIndex)
                                  ? oResolvedTex.bindlessIndex
                                  : _roDevice.GetBindlessTextureIndex(oResolvedTex);
          }
        }

        const bool bIsOpaque = IsOpaquePsyBlendMode(pSpriteDesc->m_eBlendMode);
        std::vector<SGpuParticleRenderData>& rvctTargetParticles =
            bIsOpaque ? m_vctOpaqueParticles : m_vctTransparentParticles;
        std::vector<SPendingBatch>& rvctTargetBatches =
            bIsOpaque ? m_vctOpaqueBatches : m_vctTransparentBatches;

        const uint32_t uRemainingBudget = m_oConfig.m_uMaxParticlesPerFrame - uUsedParticles;
        const uint32_t uCapacityBudget =
            static_cast<uint32_t>(rvctTargetParticles.capacity() - rvctTargetParticles.size());
        const uint32_t uCanWrite = std::min(uRemainingBudget, std::min(uCapacityBudget, uAliveInSet));
        if (uCanWrite == 0u)
        {
          m_oFrameAccumStats.m_uDroppedParticleCount += uAliveInSet;
          continue;
        }

        const uint16_t uCutoutIndex = RegisterFrameCutout(pSpriteDesc->m_oCutout);
        const bool bSortIntraSet = ShouldSortPsyParticles(pSpriteDesc->m_eBlendMode, pSpriteDesc->m_eSortMode);

        const uint32_t uStartOffset = static_cast<uint32_t>(rvctTargetParticles.size());
        rvctTargetParticles.resize(uStartOffset + uCanWrite);

        uint32_t uWritten = 0u;
        if (bSortIntraSet && (m_vctSortScratch.capacity() >= uCanWrite))
        {
          m_vctSortScratch.resize(uCanWrite);
          uWritten = PackPsySpriteParticlesSorted(
              *pSpriteDesc,
              pSetState->m_oStorage,
              oSpans,
              eSimSpace,
              rm4World,
              m_oCameraView.m_v3CameraPos,
              uBindlessTexIdx,
              m_vctSortScratch.data(),
              uCanWrite,
              rvctTargetParticles.data() + uStartOffset,
              uCanWrite,
              uCutoutIndex);
          m_oFrameAccumStats.m_uSortedParticleCount += uWritten;
        }
        else
        {
          uWritten = PackPsySpriteParticles(
              *pSpriteDesc,
              pSetState->m_oStorage,
              oSpans,
              eSimSpace,
              rm4World,
              uBindlessTexIdx,
              rvctTargetParticles.data() + uStartOffset,
              uCanWrite,
              uCutoutIndex);
        }

        rvctTargetParticles.resize(uStartOffset + uWritten);

        if (uWritten < uAliveInSet && uCanWrite < uAliveInSet)
        {
          m_oFrameAccumStats.m_uDroppedParticleCount += (uAliveInSet - uCanWrite);
        }

        if (uWritten > 0u)
        {
          SPendingBatch oBatch{};
          oBatch.m_eKind = EBatchKind::Sprite;
          oBatch.m_uParticleOffset = uStartOffset;
          oBatch.m_uParticleCount = uWritten;
          oBatch.m_uIndexCountPerSprite =
              (uCutoutIndex != 0u)
                  ? pSpriteDesc->m_oCutout.GetIndexCount()
                  : ClampIndexCountPerSprite(pSpriteDesc->m_uIndexCountPerSprite);
          oBatch.m_uTextureBindlessIndex = uBindlessTexIdx;
          oBatch.m_fAlphaCutoff = pSpriteDesc->m_fAlphaCutoff;
          oBatch.m_fDistanceSq = bIsOpaque
                                     ? 0.0f
                                     : ComputeBatchCentroidDistSq(
                                           rvctTargetParticles.data() + uStartOffset,
                                           uWritten,
                                           m_oCameraView.m_v3CameraPos);
          oBatch.m_fSortBias = pSpriteDesc->m_fSortBias;
          oBatch.m_iSortPriority = pSpriteDesc->m_iSortPriority;
          oBatch.m_uSubmitOrder = m_uNextSubmitOrder++;
          oBatch.m_eBlendMode = pSpriteDesc->m_eBlendMode;
          oBatch.m_bDoubleSided = pSpriteDesc->m_bDoubleSided;
          oBatch.m_bSoftParticles = pSpriteDesc->IsSoftParticlesActive() && m_oConfig.m_bEnableSoftParticles;
          oBatch.m_oFallbackTexture = oResolvedTex ? oResolvedTex : m_oFallbackWhite;
          rvctTargetBatches.push_back(oBatch);
          uTotalSubmitted += uWritten;
        }
      }
      else if (const SPsyMeshRenderModuleDesc* pMeshDesc = TryGetMeshRenderModuleDesc(roBinding))
      {
        const uint32_t uUsedMeshes =
            static_cast<uint32_t>(m_vctOpaqueMeshInstances.size() + m_vctTransparentMeshInstances.size());
        if (uUsedMeshes >= m_oConfig.m_uMaxParticlesPerFrame)
        {
          m_oFrameAccumStats.m_uDroppedParticleCount += uAliveInSet;
          continue;
        }

        const SGpuMeshEntry* pGpuMesh = ResolveMeshById(_roDevice, pMeshDesc->m_uMeshAssetId, _pAssetManager);
        if ((pGpuMesh == nullptr) || !pGpuMesh->m_oVertexBuffer || !pGpuMesh->m_oIndexBuffer ||
            (pGpuMesh->m_uIndexCount == 0u))
        {
          continue;
        }

        render::Texture oResolvedTex = m_oFallbackWhite;
        uint32_t uBindlessTexIdx = m_oFallbackWhite.bindlessIndex;
        if (pMeshDesc->m_uTextureBindlessIndex != render::kInvalidBindlessIndex)
        {
          uBindlessTexIdx = pMeshDesc->m_uTextureBindlessIndex;
        }
        else
        {
          oResolvedTex = ResolveTextureById(
              _roDevice,
              pMeshDesc->m_uTextureAssetId,
              pMeshDesc->m_bSrgbTexture,
              _pAssetManager);
          if (oResolvedTex)
          {
            uBindlessTexIdx = (oResolvedTex.bindlessIndex != render::kInvalidBindlessIndex)
                                  ? oResolvedTex.bindlessIndex
                                  : _roDevice.GetBindlessTextureIndex(oResolvedTex);
          }
        }

        const bool bIsOpaque = IsOpaquePsyBlendMode(pMeshDesc->m_eBlendMode);
        std::vector<SGpuParticleMeshInstanceData>& rvctTargetInstances =
            bIsOpaque ? m_vctOpaqueMeshInstances : m_vctTransparentMeshInstances;
        std::vector<SPendingBatch>& rvctTargetBatches =
            bIsOpaque ? m_vctOpaqueBatches : m_vctTransparentBatches;

        const uint32_t uRemainingBudget = m_oConfig.m_uMaxParticlesPerFrame - uUsedMeshes;
        const uint32_t uCapacityBudget =
            static_cast<uint32_t>(rvctTargetInstances.capacity() - rvctTargetInstances.size());
        const uint32_t uCanWrite = std::min(uRemainingBudget, std::min(uCapacityBudget, uAliveInSet));
        if (uCanWrite == 0u)
        {
          m_oFrameAccumStats.m_uDroppedParticleCount += uAliveInSet;
          continue;
        }

        const bool bSortIntraSet = ShouldSortPsyParticles(pMeshDesc->m_eBlendMode, pMeshDesc->m_eSortMode);
        const uint32_t uStartOffset = static_cast<uint32_t>(rvctTargetInstances.size());
        rvctTargetInstances.resize(uStartOffset + uCanWrite);

        uint32_t uWritten = 0u;
        if (bSortIntraSet && (m_vctSortScratch.capacity() >= uCanWrite))
        {
          m_vctSortScratch.resize(uCanWrite);
          uWritten = PackPsyMeshParticlesSorted(
              *pMeshDesc,
              pSetState->m_oStorage,
              oSpans,
              eSimSpace,
              rm4World,
              m_oCameraView.m_v3CameraPos,
              uBindlessTexIdx,
              m_vctSortScratch.data(),
              uCanWrite,
              rvctTargetInstances.data() + uStartOffset,
              uCanWrite);
          m_oFrameAccumStats.m_uSortedParticleCount += uWritten;
        }
        else
        {
          uWritten = PackPsyMeshParticles(
              *pMeshDesc,
              pSetState->m_oStorage,
              oSpans,
              eSimSpace,
              rm4World,
              uBindlessTexIdx,
              rvctTargetInstances.data() + uStartOffset,
              uCanWrite);
        }

        rvctTargetInstances.resize(uStartOffset + uWritten);

        if (uWritten < uAliveInSet && uCanWrite < uAliveInSet)
        {
          m_oFrameAccumStats.m_uDroppedParticleCount += (uAliveInSet - uCanWrite);
        }

        if (uWritten > 0u)
        {
          uint32_t uFirstIndex = 0u;
          uint32_t uIndexCount = pGpuMesh->m_uIndexCount;
          int32_t iBaseVertex = 0;
          if ((pMeshDesc->m_uSubmeshIndex != 0xFFFFFFFFu) &&
              (pMeshDesc->m_uSubmeshIndex < pGpuMesh->m_vctSubmeshes.size()))
          {
            const assets::MeshSubmesh& roSub = pGpuMesh->m_vctSubmeshes[pMeshDesc->m_uSubmeshIndex];
            uFirstIndex = roSub.m_uFirstIndex;
            uIndexCount = roSub.m_uIndexCount;
            iBaseVertex = static_cast<int32_t>(roSub.m_uBaseVertex);
          }

          SPendingBatch oBatch{};
          oBatch.m_eKind = EBatchKind::Mesh;
          oBatch.m_uParticleOffset = uStartOffset;
          oBatch.m_uParticleCount = uWritten;
          oBatch.m_uIndexCountPerSprite = 0u;
          oBatch.m_uTextureBindlessIndex = uBindlessTexIdx;
          oBatch.m_fAlphaCutoff = pMeshDesc->m_fAlphaCutoff;
          oBatch.m_fDistanceSq = bIsOpaque
                                     ? 0.0f
                                     : ComputeMeshBatchCentroidDistSq(
                                           rvctTargetInstances.data() + uStartOffset,
                                           uWritten,
                                           m_oCameraView.m_v3CameraPos);
          oBatch.m_fSortBias = pMeshDesc->m_fSortBias;
          oBatch.m_iSortPriority = pMeshDesc->m_iSortPriority;
          oBatch.m_uSubmitOrder = m_uNextSubmitOrder++;
          oBatch.m_eBlendMode = pMeshDesc->m_eBlendMode;
          oBatch.m_bDoubleSided = pMeshDesc->m_bDoubleSided;
          oBatch.m_bSoftParticles = pMeshDesc->IsSoftParticlesActive() && m_oConfig.m_bEnableSoftParticles;
          oBatch.m_oFallbackTexture = oResolvedTex ? oResolvedTex : m_oFallbackWhite;
          oBatch.m_oMeshVertices = render::BufferRange{
              pGpuMesh->m_oVertexBuffer,
              0u,
              pGpuMesh->m_oVertexBuffer.size};
          oBatch.m_oMeshIndices = render::BufferRange{
              pGpuMesh->m_oIndexBuffer,
              uFirstIndex * static_cast<uint32_t>(sizeof(uint32_t)),
              uIndexCount * static_cast<uint32_t>(sizeof(uint32_t))};
          oBatch.m_uMeshIndexCount = uIndexCount;
          oBatch.m_iMeshBaseVertex = iBaseVertex;
          rvctTargetBatches.push_back(oBatch);
          uTotalSubmitted += uWritten;
        }
      }
      else if (const SPsyRibbonRenderModuleDesc* pRibbonDesc = TryGetRibbonRenderModuleDesc(roBinding))
      {
        const uint32_t uUsedNodes =
            static_cast<uint32_t>(m_vctOpaqueRibbonNodes.size() + m_vctTransparentRibbonNodes.size());
        if (uUsedNodes >= m_oConfig.m_uMaxParticlesPerFrame)
        {
          m_oFrameAccumStats.m_uDroppedParticleCount += uAliveInSet;
          continue;
        }

        render::Texture oResolvedTex = m_oFallbackWhite;
        uint32_t uBindlessTexIdx = m_oFallbackWhite.bindlessIndex;
        if (pRibbonDesc->m_uTextureBindlessIndex != render::kInvalidBindlessIndex)
        {
          uBindlessTexIdx = pRibbonDesc->m_uTextureBindlessIndex;
        }
        else
        {
          oResolvedTex = ResolveTextureById(
              _roDevice,
              pRibbonDesc->m_uTextureAssetId,
              pRibbonDesc->m_bSrgbTexture,
              _pAssetManager);
          if (oResolvedTex)
          {
            uBindlessTexIdx = (oResolvedTex.bindlessIndex != render::kInvalidBindlessIndex)
                                  ? oResolvedTex.bindlessIndex
                                  : _roDevice.GetBindlessTextureIndex(oResolvedTex);
          }
        }

        const bool bIsOpaque = IsOpaquePsyBlendMode(pRibbonDesc->m_eBlendMode);
        std::vector<SGpuParticleRibbonNodeData>& rvctTargetNodes =
            bIsOpaque ? m_vctOpaqueRibbonNodes : m_vctTransparentRibbonNodes;
        std::vector<SPendingBatch>& rvctTargetBatches =
            bIsOpaque ? m_vctOpaqueBatches : m_vctTransparentBatches;

        const uint32_t uRemainingBudget = m_oConfig.m_uMaxParticlesPerFrame - uUsedNodes;
        const uint32_t uCapacityBudget =
            static_cast<uint32_t>(rvctTargetNodes.capacity() - rvctTargetNodes.size());
        const uint32_t uCanWrite = std::min(uRemainingBudget, std::min(uCapacityBudget, uAliveInSet));
        if (uCanWrite == 0u)
        {
          m_oFrameAccumStats.m_uDroppedParticleCount += uAliveInSet;
          continue;
        }

        const uint32_t uStartOffset = static_cast<uint32_t>(rvctTargetNodes.size());
        rvctTargetNodes.resize(uStartOffset + uCanWrite);

        uint32_t uConnectedSegments = 0u;
        const uint32_t uWritten = PackPsyRibbonNodes(
            *pRibbonDesc,
            pSetState->m_oStorage,
            oSpans,
            eSimSpace,
            rm4World,
            uBindlessTexIdx,
            rvctTargetNodes.data() + uStartOffset,
            uCanWrite,
            &uConnectedSegments);
        rvctTargetNodes.resize(uStartOffset + uWritten);

        if (uWritten < uAliveInSet && uCanWrite < uAliveInSet)
        {
          m_oFrameAccumStats.m_uDroppedParticleCount += (uAliveInSet - uCanWrite);
        }

        if ((uWritten >= 2u) && (uConnectedSegments > 0u))
        {
          SPendingBatch oBatch{};
          oBatch.m_eKind = EBatchKind::Ribbon;
          oBatch.m_uParticleOffset = uStartOffset;
          oBatch.m_uParticleCount = uWritten;
          oBatch.m_uIndexCountPerSprite = kPsyQuadIndexCount;
          oBatch.m_uTextureBindlessIndex = uBindlessTexIdx;
          oBatch.m_fAlphaCutoff = pRibbonDesc->m_fAlphaCutoff;
          oBatch.m_fDistanceSq = bIsOpaque
                                     ? 0.0f
                                     : ComputeRibbonBatchCentroidDistSq(
                                           rvctTargetNodes.data() + uStartOffset,
                                           uWritten,
                                           m_oCameraView.m_v3CameraPos);
          oBatch.m_fSortBias = pRibbonDesc->m_fSortBias;
          oBatch.m_iSortPriority = pRibbonDesc->m_iSortPriority;
          oBatch.m_uSubmitOrder = m_uNextSubmitOrder++;
          oBatch.m_eBlendMode = pRibbonDesc->m_eBlendMode;
          oBatch.m_bDoubleSided = pRibbonDesc->m_bDoubleSided;
          oBatch.m_bSoftParticles = pRibbonDesc->IsSoftParticlesActive() && m_oConfig.m_bEnableSoftParticles;
          oBatch.m_oFallbackTexture = oResolvedTex ? oResolvedTex : m_oFallbackWhite;
          rvctTargetBatches.push_back(oBatch);
          uTotalSubmitted += uWritten;
        }
        else if (uWritten > 0u)
        {
          // Ribbon had < 2 connected nodes (e.g. only 1-point ribbons): rewind staging so zero draw calls emit.
          rvctTargetNodes.resize(uStartOffset);
        }
      }
    }
  }

  return uTotalSubmitted;
}

uint32_t CPsyRenderPass::SubmitPool(
    render::IRenderDevice& _roDevice,
    const CParticleSystemPool& _roPool,
    const assets::CAssetManager* _pAssetManager)
{
  if (!m_bInitialized || !_roPool.IsInitialized())
  {
    return 0u;
  }

  uint32_t uTotalSubmitted = 0u;
  const uint32_t uActiveCount = _roPool.ActiveCount();
  for (uint32_t uIdx = 0u; uIdx < uActiveCount; ++uIdx)
  {
    const CParticleSystemInstance* pInst = _roPool.GetActiveInstanceAt(uIdx);
    if (pInst != nullptr)
    {
      uTotalSubmitted += SubmitInstance(_roDevice, *pInst, _pAssetManager);
    }
  }
  return uTotalSubmitted;
}

bool CPsyRenderPass::SubmitBatch(
    const SGpuParticleRenderData* _pParticles,
    uint32_t _uParticleCount,
    const SPsyDrawBatchDesc& _roBatchDesc) noexcept
{
  if (!m_bInitialized || (_pParticles == nullptr) || (_uParticleCount == 0u))
  {
    return false;
  }

  const uint32_t uUsedBatches =
      static_cast<uint32_t>(m_vctOpaqueBatches.size() + m_vctTransparentBatches.size());
  const uint32_t uUsedParticles =
      static_cast<uint32_t>(m_vctOpaqueParticles.size() + m_vctTransparentParticles.size());

  if ((uUsedBatches >= m_oConfig.m_uMaxBatchesPerFrame) ||
      (uUsedParticles >= m_oConfig.m_uMaxParticlesPerFrame))
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += _uParticleCount;
    return false;
  }

  const bool bIsOpaque = IsOpaquePsyBlendMode(_roBatchDesc.m_eBlendMode);
  std::vector<SGpuParticleRenderData>& rvctTargetParticles =
      bIsOpaque ? m_vctOpaqueParticles : m_vctTransparentParticles;
  std::vector<SPendingBatch>& rvctTargetBatches =
      bIsOpaque ? m_vctOpaqueBatches : m_vctTransparentBatches;

  const uint32_t uRemainingBudget = m_oConfig.m_uMaxParticlesPerFrame - uUsedParticles;
  const uint32_t uCapacityBudget =
      static_cast<uint32_t>(rvctTargetParticles.capacity() - rvctTargetParticles.size());
  const uint32_t uWriteCount = std::min(_uParticleCount, std::min(uRemainingBudget, uCapacityBudget));
  if (uWriteCount == 0u)
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += _uParticleCount;
    return false;
  }
  if (uWriteCount < _uParticleCount)
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += (_uParticleCount - uWriteCount);
  }

  const uint16_t uCutoutIndex = RegisterFrameCutout(_roBatchDesc.m_oCutout);
  const bool bSortIntraSet = ShouldSortPsyParticles(_roBatchDesc.m_eBlendMode, _roBatchDesc.m_eSortMode);

  const uint32_t uStartOffset = static_cast<uint32_t>(rvctTargetParticles.size());
  rvctTargetParticles.resize(uStartOffset + uWriteCount);
  SGpuParticleRenderData* pDst = rvctTargetParticles.data() + uStartOffset;

  if (bSortIntraSet && (m_vctSortScratch.capacity() >= uWriteCount))
  {
    m_vctSortScratch.resize(uWriteCount);
    for (uint32_t uIdx = 0u; uIdx < uWriteCount; ++uIdx)
    {
      const core::math::Vec4& rv4Pos = _pParticles[uIdx].m_v4PositionAndRoll;
      const core::math::Vec3 v3Delta(
          rv4Pos.m_fX - m_oCameraView.m_v3CameraPos.m_fX,
          rv4Pos.m_fY - m_oCameraView.m_v3CameraPos.m_fY,
          rv4Pos.m_fZ - m_oCameraView.m_v3CameraPos.m_fZ);
      m_vctSortScratch[uIdx] = SPsySortKey{v3Delta.LengthSquared(), uIdx};
    }
    std::sort(
        m_vctSortScratch.begin(),
        m_vctSortScratch.begin() + static_cast<std::ptrdiff_t>(uWriteCount),
        [](const SPsySortKey& _roA, const SPsySortKey& _roB) noexcept {
          if (_roA.m_fDistSq != _roB.m_fDistSq)
          {
            return _roA.m_fDistSq > _roB.m_fDistSq;
          }
          return _roA.m_uSlotIndex < _roB.m_uSlotIndex;
        });
    for (uint32_t uIdx = 0u; uIdx < uWriteCount; ++uIdx)
    {
      pDst[uIdx] = _pParticles[m_vctSortScratch[uIdx].m_uSlotIndex];
      if (uCutoutIndex != 0u)
      {
        pDst[uIdx].m_uAuxData0 =
            (pDst[uIdx].m_uAuxData0 & 0xFFFFu) | (static_cast<uint32_t>(uCutoutIndex) << 16u);
      }
    }
    m_oFrameAccumStats.m_uSortedParticleCount += uWriteCount;
  }
  else
  {
    std::memcpy(
        pDst,
        _pParticles,
        static_cast<size_t>(uWriteCount) * sizeof(SGpuParticleRenderData));
    if (uCutoutIndex != 0u)
    {
      for (uint32_t uIdx = 0u; uIdx < uWriteCount; ++uIdx)
      {
        pDst[uIdx].m_uAuxData0 =
            (pDst[uIdx].m_uAuxData0 & 0xFFFFu) | (static_cast<uint32_t>(uCutoutIndex) << 16u);
      }
    }
  }

  SPendingBatch oBatch{};
  oBatch.m_eKind = EBatchKind::Sprite;
  oBatch.m_uParticleOffset = uStartOffset;
  oBatch.m_uParticleCount = uWriteCount;
  oBatch.m_uIndexCountPerSprite =
      (uCutoutIndex != 0u)
          ? _roBatchDesc.m_oCutout.GetIndexCount()
          : ClampIndexCountPerSprite(_roBatchDesc.m_uIndexCountPerSprite);
  oBatch.m_uTextureBindlessIndex =
      (_roBatchDesc.m_uTextureBindlessIndex != render::kInvalidBindlessIndex)
          ? _roBatchDesc.m_uTextureBindlessIndex
          : m_oFallbackWhite.bindlessIndex;
  oBatch.m_fAlphaCutoff = _roBatchDesc.m_fAlphaCutoff;
  oBatch.m_fDistanceSq = bIsOpaque
                             ? 0.0f
                             : ComputeBatchCentroidDistSq(pDst, uWriteCount, m_oCameraView.m_v3CameraPos);
  oBatch.m_fSortBias = _roBatchDesc.m_fSortBias;
  oBatch.m_iSortPriority = _roBatchDesc.m_iSortPriority;
  oBatch.m_uSubmitOrder = m_uNextSubmitOrder++;
  oBatch.m_eBlendMode = _roBatchDesc.m_eBlendMode;
  oBatch.m_bDoubleSided = _roBatchDesc.m_bDoubleSided;
  oBatch.m_bSoftParticles =
      IsTransparentPsyBlendMode(_roBatchDesc.m_eBlendMode) &&
      _roBatchDesc.m_bSoftParticles &&
      m_oConfig.m_bEnableSoftParticles;
  oBatch.m_oFallbackTexture =
      _roBatchDesc.m_oFallbackTexture ? _roBatchDesc.m_oFallbackTexture : m_oFallbackWhite;
  rvctTargetBatches.push_back(oBatch);
  return true;
}

bool CPsyRenderPass::SubmitMeshBatch(
    const SGpuParticleMeshInstanceData* _pInstances,
    uint32_t _uInstanceCount,
    const SPsyMeshDrawBatchDesc& _roBatchDesc) noexcept
{
  if (!m_bInitialized || (_pInstances == nullptr) || (_uInstanceCount == 0u))
  {
    return false;
  }

  const uint32_t uUsedBatches =
      static_cast<uint32_t>(m_vctOpaqueBatches.size() + m_vctTransparentBatches.size());
  const uint32_t uUsedMeshes =
      static_cast<uint32_t>(m_vctOpaqueMeshInstances.size() + m_vctTransparentMeshInstances.size());

  if ((uUsedBatches >= m_oConfig.m_uMaxBatchesPerFrame) ||
      (uUsedMeshes >= m_oConfig.m_uMaxParticlesPerFrame))
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += _uInstanceCount;
    return false;
  }

  const bool bIsOpaque = IsOpaquePsyBlendMode(_roBatchDesc.m_eBlendMode);
  std::vector<SGpuParticleMeshInstanceData>& rvctTarget =
      bIsOpaque ? m_vctOpaqueMeshInstances : m_vctTransparentMeshInstances;
  std::vector<SPendingBatch>& rvctTargetBatches =
      bIsOpaque ? m_vctOpaqueBatches : m_vctTransparentBatches;

  const uint32_t uRemaining = m_oConfig.m_uMaxParticlesPerFrame - uUsedMeshes;
  const uint32_t uCap = static_cast<uint32_t>(rvctTarget.capacity() - rvctTarget.size());
  const uint32_t uWriteCount = std::min(_uInstanceCount, std::min(uRemaining, uCap));
  if (uWriteCount == 0u)
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += _uInstanceCount;
    return false;
  }
  if (uWriteCount < _uInstanceCount)
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += (_uInstanceCount - uWriteCount);
  }

  const uint32_t uStartOffset = static_cast<uint32_t>(rvctTarget.size());
  rvctTarget.resize(uStartOffset + uWriteCount);
  SGpuParticleMeshInstanceData* pDst = rvctTarget.data() + uStartOffset;

  const bool bSortIntraSet = ShouldSortPsyParticles(_roBatchDesc.m_eBlendMode, _roBatchDesc.m_eSortMode);
  if (bSortIntraSet && (m_vctSortScratch.capacity() >= uWriteCount))
  {
    m_vctSortScratch.resize(uWriteCount);
    for (uint32_t uIdx = 0u; uIdx < uWriteCount; ++uIdx)
    {
      const core::math::Vec3 v3Delta(
          _pInstances[uIdx].m_v4ModelRow0.m_fW - m_oCameraView.m_v3CameraPos.m_fX,
          _pInstances[uIdx].m_v4ModelRow1.m_fW - m_oCameraView.m_v3CameraPos.m_fY,
          _pInstances[uIdx].m_v4ModelRow2.m_fW - m_oCameraView.m_v3CameraPos.m_fZ);
      m_vctSortScratch[uIdx] = SPsySortKey{v3Delta.LengthSquared(), uIdx};
    }
    std::sort(
        m_vctSortScratch.begin(),
        m_vctSortScratch.begin() + static_cast<std::ptrdiff_t>(uWriteCount),
        [](const SPsySortKey& _roA, const SPsySortKey& _roB) noexcept {
          if (_roA.m_fDistSq != _roB.m_fDistSq)
          {
            return _roA.m_fDistSq > _roB.m_fDistSq;
          }
          return _roA.m_uSlotIndex < _roB.m_uSlotIndex;
        });
    for (uint32_t uIdx = 0u; uIdx < uWriteCount; ++uIdx)
    {
      pDst[uIdx] = _pInstances[m_vctSortScratch[uIdx].m_uSlotIndex];
    }
    m_oFrameAccumStats.m_uSortedParticleCount += uWriteCount;
  }
  else
  {
    std::memcpy(
        pDst,
        _pInstances,
        static_cast<size_t>(uWriteCount) * sizeof(SGpuParticleMeshInstanceData));
  }

  const bool bHasCustomMesh =
      static_cast<bool>(_roBatchDesc.m_oVertices.buffer) &&
      static_cast<bool>(_roBatchDesc.m_oIndices.buffer) &&
      (_roBatchDesc.m_uIndexCount > 0u);

  SPendingBatch oBatch{};
  oBatch.m_eKind = EBatchKind::Mesh;
  oBatch.m_uParticleOffset = uStartOffset;
  oBatch.m_uParticleCount = uWriteCount;
  oBatch.m_uIndexCountPerSprite = 0u;
  oBatch.m_uTextureBindlessIndex =
      (_roBatchDesc.m_uTextureBindlessIndex != render::kInvalidBindlessIndex)
          ? _roBatchDesc.m_uTextureBindlessIndex
          : m_oFallbackWhite.bindlessIndex;
  oBatch.m_fAlphaCutoff = _roBatchDesc.m_fAlphaCutoff;
  oBatch.m_fDistanceSq = bIsOpaque
                             ? 0.0f
                             : ComputeMeshBatchCentroidDistSq(pDst, uWriteCount, m_oCameraView.m_v3CameraPos);
  oBatch.m_fSortBias = _roBatchDesc.m_fSortBias;
  oBatch.m_iSortPriority = _roBatchDesc.m_iSortPriority;
  oBatch.m_uSubmitOrder = m_uNextSubmitOrder++;
  oBatch.m_eBlendMode = _roBatchDesc.m_eBlendMode;
  oBatch.m_bDoubleSided = _roBatchDesc.m_bDoubleSided;
  oBatch.m_bSoftParticles =
      IsTransparentPsyBlendMode(_roBatchDesc.m_eBlendMode) &&
      _roBatchDesc.m_bSoftParticles &&
      m_oConfig.m_bEnableSoftParticles;
  oBatch.m_oFallbackTexture =
      _roBatchDesc.m_oFallbackTexture ? _roBatchDesc.m_oFallbackTexture : m_oFallbackWhite;
  if (bHasCustomMesh)
  {
    oBatch.m_oMeshVertices = _roBatchDesc.m_oVertices;
    oBatch.m_oMeshIndices = _roBatchDesc.m_oIndices;
    oBatch.m_uMeshIndexCount = _roBatchDesc.m_uIndexCount;
    oBatch.m_iMeshBaseVertex = _roBatchDesc.m_iBaseVertex;
  }
  else
  {
    oBatch.m_oMeshVertices =
        render::BufferRange{m_oFallbackMesh.m_oVertexBuffer, 0u, m_oFallbackMesh.m_oVertexBuffer.size};
    oBatch.m_oMeshIndices =
        render::BufferRange{m_oFallbackMesh.m_oIndexBuffer, 0u, m_oFallbackMesh.m_oIndexBuffer.size};
    oBatch.m_uMeshIndexCount = m_oFallbackMesh.m_uIndexCount;
    oBatch.m_iMeshBaseVertex = 0;
  }
  rvctTargetBatches.push_back(oBatch);
  return true;
}

bool CPsyRenderPass::SubmitRibbonBatch(
    const SGpuParticleRibbonNodeData* _pNodes,
    uint32_t _uNodeCount,
    const SPsyRibbonDrawBatchDesc& _roBatchDesc) noexcept
{
  if (!m_bInitialized || (_pNodes == nullptr) || (_uNodeCount < 2u))
  {
    return false;
  }

  const uint32_t uUsedBatches =
      static_cast<uint32_t>(m_vctOpaqueBatches.size() + m_vctTransparentBatches.size());
  const uint32_t uUsedNodes =
      static_cast<uint32_t>(m_vctOpaqueRibbonNodes.size() + m_vctTransparentRibbonNodes.size());

  if ((uUsedBatches >= m_oConfig.m_uMaxBatchesPerFrame) ||
      (uUsedNodes >= m_oConfig.m_uMaxParticlesPerFrame))
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += _uNodeCount;
    return false;
  }

  const bool bIsOpaque = IsOpaquePsyBlendMode(_roBatchDesc.m_eBlendMode);
  std::vector<SGpuParticleRibbonNodeData>& rvctTarget =
      bIsOpaque ? m_vctOpaqueRibbonNodes : m_vctTransparentRibbonNodes;
  std::vector<SPendingBatch>& rvctTargetBatches =
      bIsOpaque ? m_vctOpaqueBatches : m_vctTransparentBatches;

  const uint32_t uRemaining = m_oConfig.m_uMaxParticlesPerFrame - uUsedNodes;
  const uint32_t uCap = static_cast<uint32_t>(rvctTarget.capacity() - rvctTarget.size());
  const uint32_t uWriteCount = std::min(_uNodeCount, std::min(uRemaining, uCap));
  if (uWriteCount < 2u)
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += _uNodeCount;
    return false;
  }
  if (uWriteCount < _uNodeCount)
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += (_uNodeCount - uWriteCount);
  }

  const uint32_t uStartOffset = static_cast<uint32_t>(rvctTarget.size());
  rvctTarget.resize(uStartOffset + uWriteCount);
  SGpuParticleRibbonNodeData* pDst = rvctTarget.data() + uStartOffset;
  std::memcpy(
      pDst,
      _pNodes,
      static_cast<size_t>(uWriteCount) * sizeof(SGpuParticleRibbonNodeData));
  // Ensure the final node in the batch never claims connectivity past the batch boundary.
  pDst[uWriteCount - 1u].m_uSegmentFlags &= ~kGpuRibbonFlagConnectNext;

  SPendingBatch oBatch{};
  oBatch.m_eKind = EBatchKind::Ribbon;
  oBatch.m_uParticleOffset = uStartOffset;
  oBatch.m_uParticleCount = uWriteCount;
  oBatch.m_uIndexCountPerSprite = kPsyQuadIndexCount;
  oBatch.m_uTextureBindlessIndex =
      (_roBatchDesc.m_uTextureBindlessIndex != render::kInvalidBindlessIndex)
          ? _roBatchDesc.m_uTextureBindlessIndex
          : m_oFallbackWhite.bindlessIndex;
  oBatch.m_fAlphaCutoff = _roBatchDesc.m_fAlphaCutoff;
  oBatch.m_fDistanceSq = bIsOpaque
                             ? 0.0f
                             : ComputeRibbonBatchCentroidDistSq(pDst, uWriteCount, m_oCameraView.m_v3CameraPos);
  oBatch.m_fSortBias = _roBatchDesc.m_fSortBias;
  oBatch.m_iSortPriority = _roBatchDesc.m_iSortPriority;
  oBatch.m_uSubmitOrder = m_uNextSubmitOrder++;
  oBatch.m_eBlendMode = _roBatchDesc.m_eBlendMode;
  oBatch.m_bDoubleSided = _roBatchDesc.m_bDoubleSided;
  oBatch.m_bSoftParticles =
      IsTransparentPsyBlendMode(_roBatchDesc.m_eBlendMode) &&
      _roBatchDesc.m_bSoftParticles &&
      m_oConfig.m_bEnableSoftParticles;
  oBatch.m_oFallbackTexture =
      _roBatchDesc.m_oFallbackTexture ? _roBatchDesc.m_oFallbackTexture : m_oFallbackWhite;
  rvctTargetBatches.push_back(oBatch);
  return true;
}

render::RGPassHandle CPsyRenderPass::AddOpaquePassToRenderGraph(
    render::CRenderGraph& _roGraph,
    render::RGResourceHandle _hColorTarget,
    render::RGResourceHandle _hDepthTarget,
    render::ELoadOp _eColorLoadOp,
    render::Color _oClearColor,
    render::ELoadOp _eDepthLoadOp,
    const char* _pPassName)
{
  return _roGraph.AddPass(
      (_pPassName != nullptr) ? _pPassName : "PsyOpaquePass",
      [_hColorTarget, _hDepthTarget, _eColorLoadOp, _oClearColor, _eDepthLoadOp](
          render::CRGPassBuilder& _roBuilder) {
        _roBuilder.WriteColor(_hColorTarget, _eColorLoadOp, _oClearColor, render::EStoreOp::Store);
        _roBuilder.WriteDepth(
            _hDepthTarget,
            _eDepthLoadOp,
            render::kReverseZClearDepth,
            render::EStoreOp::Store);
      },
      [this](render::IRenderDevice& _roDev, const render::CRGPassContext&) {
        ExecuteOpaque(_roDev);
      });
}

SPsyRenderGraphPasses CPsyRenderPass::AddTransparentPassToRenderGraph(
    render::CRenderGraph& _roGraph,
    render::IRenderDevice& _roDevice,
    render::RGResourceHandle _hColorTarget,
    render::RGResourceHandle _hDepthTarget,
    int _iTargetWidth,
    int _iTargetHeight,
    const char* _pPassName,
    const char* _pCopyPassName)
{
  SPsyRenderGraphPasses oPasses{};
  const bool bSoftEnabled = m_oConfig.m_bEnableSoftParticles;
  const bool bSimultaneousDepth = _roDevice.SupportsSimultaneousDepthReadAndTest();

  if (bSoftEnabled && !bSimultaneousDepth)
  {
    // Metal / non-simultaneous depth path: copy scene depth into a transient sampleable D32Float texture
    // outside any active render pass encoder before binding read-only depth in PsyTransparentPass.
    render::RGTextureDesc oCopyDesc{};
    oCopyDesc.m_pName = "PsySoftParticleDepthCopy";
    oCopyDesc.m_iWidth = std::max(1, _iTargetWidth);
    oCopyDesc.m_iHeight = std::max(1, _iTargetHeight);
    oCopyDesc.m_eFormat = render::ETextureFormat::D32Float;
    const render::RGResourceHandle hDepthCopy = _roGraph.CreateTransientTexture(oCopyDesc);

    oPasses.m_hDepthCopyPass = _roGraph.AddDepthCopyPass(
        _hDepthTarget,
        hDepthCopy,
        (_pCopyPassName != nullptr) ? _pCopyPassName : "PsyDepthCopyPass");
    oPasses.m_hSampledDepth = hDepthCopy;

    oPasses.m_hTransparentPass = _roGraph.AddPass(
        (_pPassName != nullptr) ? _pPassName : "PsyTransparentPass",
        [_hColorTarget, _hDepthTarget, hDepthCopy](render::CRGPassBuilder& _roBuilder) {
          _roBuilder.Read(hDepthCopy, render::EResourceState::ShaderRead);
          _roBuilder.WriteColor(
              _hColorTarget,
              render::ELoadOp::Load,
              render::Color{0, 0, 0, 255},
              render::EStoreOp::Store);
          _roBuilder.ReadDepthAttachment(_hDepthTarget, render::ELoadOp::Load, render::EStoreOp::Store);
        },
        [this, hDepthCopy](render::IRenderDevice& _roDev, const render::CRGPassContext& _roCtx) {
          m_oFrameAccumStats.m_bUsedDepthCopy = true;
          const render::Texture oSampledDepth = _roCtx.GetTexture(hDepthCopy);
          ExecuteTransparent(_roDev, oSampledDepth);
        });
  }
  else
  {
    // Vulkan simultaneous read-only depth path (DEPTH_STENCIL_READ_ONLY_OPTIMAL, zero texture copy),
    // or soft-particles-disabled read-only depth testing path.
    oPasses.m_hSampledDepth = _hDepthTarget;

    oPasses.m_hTransparentPass = _roGraph.AddPass(
        (_pPassName != nullptr) ? _pPassName : "PsyTransparentPass",
        [_hColorTarget, _hDepthTarget](render::CRGPassBuilder& _roBuilder) {
          _roBuilder.WriteColor(
              _hColorTarget,
              render::ELoadOp::Load,
              render::Color{0, 0, 0, 255},
              render::EStoreOp::Store);
          _roBuilder.ReadDepthAttachment(_hDepthTarget, render::ELoadOp::Load, render::EStoreOp::Store);
        },
        [this, _hDepthTarget, bSoftEnabled, bSimultaneousDepth](
            render::IRenderDevice& _roDev,
            const render::CRGPassContext& _roCtx) {
          m_oFrameAccumStats.m_bUsedDepthReadOnly = bSoftEnabled && bSimultaneousDepth;
          render::Texture oSampledDepth{};
          if (bSoftEnabled)
          {
            oSampledDepth = _roCtx.GetTexture(_hDepthTarget);
            if (!oSampledDepth)
            {
              oSampledDepth = _roDev.GetDefaultDepthTexture();
            }
          }
          ExecuteTransparent(_roDev, oSampledDepth);
        });
  }

  return oPasses;
}

SPsyRenderGraphPasses CPsyRenderPass::AddPassesToRenderGraph(
    render::CRenderGraph& _roGraph,
    render::IRenderDevice& _roDevice,
    render::RGResourceHandle _hColorTarget,
    render::RGResourceHandle _hDepthTarget,
    int _iTargetWidth,
    int _iTargetHeight,
    render::ELoadOp _eOpaqueColorLoadOp,
    render::Color _oClearColor,
    render::ELoadOp _eOpaqueDepthLoadOp)
{
  const render::RGPassHandle hOpaque = AddOpaquePassToRenderGraph(
      _roGraph,
      _hColorTarget,
      _hDepthTarget,
      _eOpaqueColorLoadOp,
      _oClearColor,
      _eOpaqueDepthLoadOp);

  SPsyRenderGraphPasses oPasses = AddTransparentPassToRenderGraph(
      _roGraph,
      _roDevice,
      _hColorTarget,
      _hDepthTarget,
      _iTargetWidth,
      _iTargetHeight);
  oPasses.m_hOpaquePass = hOpaque;
  return oPasses;
}

void CPsyRenderPass::ExecuteOpaque(render::IRenderDevice& _roDevice)
{
  ExecuteBatchList(
      _roDevice,
      m_vctOpaqueParticles,
      m_vctOpaqueMeshInstances,
      m_vctOpaqueRibbonNodes,
      m_vctOpaqueBatches,
      render::kInvalidBindlessIndex,
      {},
      false);
  m_oLastFrameStats = m_oFrameAccumStats;
}

void CPsyRenderPass::ExecuteTransparent(
    render::IRenderDevice& _roDevice,
    render::Texture _oSampledDepthTexture)
{
  // Global level transparency sort (F6-03c, PLAN_PSY.md §5.3):
  // Sort transparent batches (Sprite, Mesh, Ribbon unified) in-place (zero heap allocations):
  //   1. m_iSortPriority ascending (lower priority layers draw first, higher draw on top)
  //   2. (m_fDistanceSq + m_fSortBias) descending (back-to-front by squared distance, no sqrt)
  //   3. m_uSubmitOrder ascending (deterministic tie-breaker)
  if (m_vctTransparentBatches.size() > 1u)
  {
    std::sort(
        m_vctTransparentBatches.begin(),
        m_vctTransparentBatches.end(),
        [](const SPendingBatch& _roA, const SPendingBatch& _roB) noexcept {
          if (_roA.m_iSortPriority != _roB.m_iSortPriority)
          {
            return _roA.m_iSortPriority < _roB.m_iSortPriority;
          }
          const float fEffA = _roA.m_fDistanceSq + _roA.m_fSortBias;
          const float fEffB = _roB.m_fDistanceSq + _roB.m_fSortBias;
          if (fEffA != fEffB)
          {
            return fEffA > fEffB;
          }
          return _roA.m_uSubmitOrder < _roB.m_uSubmitOrder;
        });
  }
  m_oFrameAccumStats.m_uSortedTransparentBatchCount =
      static_cast<uint32_t>(m_vctTransparentBatches.size());

  uint32_t uDepthBindlessIdx = render::kInvalidBindlessIndex;
  if (m_oConfig.m_bEnableSoftParticles && _oSampledDepthTexture)
  {
    uDepthBindlessIdx =
        (_oSampledDepthTexture.bindlessIndex != render::kInvalidBindlessIndex)
            ? _oSampledDepthTexture.bindlessIndex
            : _roDevice.GetBindlessTextureIndex(_oSampledDepthTexture);
  }

  ExecuteBatchList(
      _roDevice,
      m_vctTransparentParticles,
      m_vctTransparentMeshInstances,
      m_vctTransparentRibbonNodes,
      m_vctTransparentBatches,
      uDepthBindlessIdx,
      _oSampledDepthTexture,
      true);
  m_oLastFrameStats = m_oFrameAccumStats;
}

render::Pipeline3D CPsyRenderPass::SelectPipeline(
    EBatchKind _eKind,
    EPsyBlendMode _eBlendMode,
    bool _bDoubleSided) const noexcept
{
  const render::Pipeline3D* pTable = m_aoPipelines;
  if (_eKind == EBatchKind::Mesh)
  {
    pTable = m_aoMeshPipelines;
  }
  else if (_eKind == EBatchKind::Ribbon)
  {
    pTable = m_aoRibbonPipelines;
  }

  switch (_eBlendMode)
  {
    case EPsyBlendMode::Opaque:
    case EPsyBlendMode::AlphaTest:
      return _bDoubleSided
                 ? pTable[static_cast<size_t>(EPipelineVariant::OpaqueDoubleSided)]
                 : pTable[static_cast<size_t>(EPipelineVariant::OpaqueBackCull)];
    case EPsyBlendMode::AlphaBlend:
      return pTable[static_cast<size_t>(EPipelineVariant::TransparentAlphaBlend)];
    case EPsyBlendMode::Additive:
      return pTable[static_cast<size_t>(EPipelineVariant::TransparentAdditive)];
    case EPsyBlendMode::PremultipliedAlpha:
      return pTable[static_cast<size_t>(EPipelineVariant::TransparentPremultiplied)];
  }
  return pTable[static_cast<size_t>(EPipelineVariant::TransparentAlphaBlend)];
}

render::Texture CPsyRenderPass::ResolveTextureById(
    render::IRenderDevice& _roDevice,
    assets::AssetID _uTextureAssetId,
    bool _bSrgbTexture,
    const assets::CAssetManager* _pAssetManager)
{
  if (_uTextureAssetId == assets::kInvalidAssetID)
  {
    return m_oFallbackWhite;
  }

  const STextureCacheKey oKey{_uTextureAssetId, _bSrgbTexture};
  auto it = m_dctTextureCache.find(oKey);
  if (it != m_dctTextureCache.end())
  {
    return it->second;
  }

  if (_pAssetManager != nullptr)
  {
    const assets::AssetHandle<assets::TextureAsset> hTex =
        _pAssetManager->FindHandle<assets::TextureAsset>(_uTextureAssetId);
    if (hTex)
    {
      const assets::TextureAsset* pCpuTex = _pAssetManager->Get<assets::TextureAsset>(hTex);
      if ((pCpuTex != nullptr) && pCpuTex->IsValid())
      {
        const render::Texture oUploaded =
            UploadTextureAsset(_roDevice, *pCpuTex, _bSrgbTexture);
        if (oUploaded)
        {
          m_dctTextureCache.emplace(oKey, oUploaded);
          m_vctOwnedTextures.push_back(oUploaded);
          return oUploaded;
        }
      }
    }
  }

  return m_oFallbackWhite;
}

const CPsyRenderPass::SGpuMeshEntry* CPsyRenderPass::ResolveMeshById(
    render::IRenderDevice& _roDevice,
    assets::AssetID _uMeshAssetId,
    const assets::CAssetManager* _pAssetManager)
{
  if (_uMeshAssetId == assets::kInvalidAssetID)
  {
    return &m_oFallbackMesh;
  }

  auto it = m_dctMeshCache.find(_uMeshAssetId);
  if (it != m_dctMeshCache.end())
  {
    return &it->second;
  }

  if (_pAssetManager != nullptr)
  {
    const assets::AssetHandle<assets::MeshAsset> hMesh =
        _pAssetManager->FindHandle<assets::MeshAsset>(_uMeshAssetId);
    if (hMesh)
    {
      const assets::MeshAsset* pCpuMesh = _pAssetManager->Get<assets::MeshAsset>(hMesh);
      if ((pCpuMesh != nullptr) && !pCpuMesh->IsEmpty() && !pCpuMesh->m_vctIndices.empty())
      {
        render::BufferDesc oVbDesc{};
        oVbDesc.size = static_cast<uint32_t>(pCpuMesh->m_vctVertices.size() * sizeof(assets::MeshVertex));
        oVbDesc.usage = render::BufferUsage::Vertex;
        oVbDesc.ring = false;
        oVbDesc.initialData = pCpuMesh->m_vctVertices.data();

        render::BufferDesc oIbDesc{};
        oIbDesc.size = static_cast<uint32_t>(pCpuMesh->m_vctIndices.size() * sizeof(uint32_t));
        oIbDesc.usage = render::BufferUsage::Index;
        oIbDesc.ring = false;
        oIbDesc.initialData = pCpuMesh->m_vctIndices.data();

        SGpuMeshEntry oEntry{};
        oEntry.m_oVertexBuffer = _roDevice.CreateBuffer(oVbDesc);
        oEntry.m_oIndexBuffer = _roDevice.CreateBuffer(oIbDesc);
        oEntry.m_uIndexCount = static_cast<uint32_t>(pCpuMesh->m_vctIndices.size());
        oEntry.m_vctSubmeshes = pCpuMesh->m_vctSubmeshes;

        if (oEntry.m_oVertexBuffer && oEntry.m_oIndexBuffer)
        {
          auto [itInserted, bOk] = m_dctMeshCache.emplace(_uMeshAssetId, std::move(oEntry));
          (void)bOk;
          return &itInserted->second;
        }
        if (oEntry.m_oVertexBuffer)
        {
          _roDevice.DestroyBuffer(oEntry.m_oVertexBuffer);
        }
        if (oEntry.m_oIndexBuffer)
        {
          _roDevice.DestroyBuffer(oEntry.m_oIndexBuffer);
        }
      }
    }
  }

  return &m_oFallbackMesh;
}

void CPsyRenderPass::ExecuteBatchList(
    render::IRenderDevice& _roDevice,
    const std::vector<SGpuParticleRenderData>& _rvctSprites,
    const std::vector<SGpuParticleMeshInstanceData>& _rvctMeshInstances,
    const std::vector<SGpuParticleRibbonNodeData>& _rvctRibbonNodes,
    const std::vector<SPendingBatch>& _rvctBatches,
    uint32_t _uDepthBindlessIndex,
    render::Texture _oDepthFallbackTexture,
    bool _bIsTransparentPass)
{
  if (!m_bInitialized || _rvctBatches.empty())
  {
    return;
  }

  render::BufferRange oSpriteRange{};
  if (!_rvctSprites.empty() && m_oParticleRingBuffer)
  {
    const uint32_t uUploadBytes =
        static_cast<uint32_t>(_rvctSprites.size() * sizeof(SGpuParticleRenderData));
    const render::RingAllocation oRingAlloc =
        _roDevice.RingAllocate(m_oParticleRingBuffer, uUploadBytes, 16u);
    if (oRingAlloc)
    {
      std::memcpy(oRingAlloc.pData, _rvctSprites.data(), uUploadBytes);
      oSpriteRange = render::BufferRange{oRingAlloc.buffer, oRingAlloc.offset, oRingAlloc.size};
      m_oFrameAccumStats.m_uRingBytesUploaded += uUploadBytes;
    }
  }

  render::BufferRange oMeshRange{};
  if (!_rvctMeshInstances.empty() && m_oMeshInstanceRingBuffer)
  {
    const uint32_t uUploadBytes =
        static_cast<uint32_t>(_rvctMeshInstances.size() * sizeof(SGpuParticleMeshInstanceData));
    const render::RingAllocation oRingAlloc =
        _roDevice.RingAllocate(m_oMeshInstanceRingBuffer, uUploadBytes, 16u);
    if (oRingAlloc)
    {
      std::memcpy(oRingAlloc.pData, _rvctMeshInstances.data(), uUploadBytes);
      oMeshRange = render::BufferRange{oRingAlloc.buffer, oRingAlloc.offset, oRingAlloc.size};
      m_oFrameAccumStats.m_uRingBytesUploaded += uUploadBytes;
    }
  }

  render::BufferRange oRibbonRange{};
  if (!_rvctRibbonNodes.empty() && m_oRibbonNodeRingBuffer)
  {
    const uint32_t uUploadBytes =
        static_cast<uint32_t>(_rvctRibbonNodes.size() * sizeof(SGpuParticleRibbonNodeData));
    const render::RingAllocation oRingAlloc =
        _roDevice.RingAllocate(m_oRibbonNodeRingBuffer, uUploadBytes, 16u);
    if (oRingAlloc)
    {
      std::memcpy(oRingAlloc.pData, _rvctRibbonNodes.data(), uUploadBytes);
      oRibbonRange = render::BufferRange{oRingAlloc.buffer, oRingAlloc.offset, oRingAlloc.size};
      m_oFrameAccumStats.m_uRingBytesUploaded += uUploadBytes;
    }
  }

  // Upload & bind F6-03c convex cutout polygon table SSBO at slot 1 (kPsyCutoutStorageSlot) when sprites exist.
  if (static_cast<bool>(oSpriteRange.buffer) && m_oCutoutRingBuffer && !m_vctFrameCutouts.empty())
  {
    const uint32_t uCutoutBytes =
        static_cast<uint32_t>(m_vctFrameCutouts.size() * sizeof(SGpuParticleCutout));
    const render::RingAllocation oCutoutAlloc =
        _roDevice.RingAllocate(m_oCutoutRingBuffer, uCutoutBytes, 16u);
    if (oCutoutAlloc)
    {
      std::memcpy(oCutoutAlloc.pData, m_vctFrameCutouts.data(), uCutoutBytes);
      _roDevice.BindStorageBuffer(
          kPsyCutoutStorageSlot,
          render::BufferRange{oCutoutAlloc.buffer, oCutoutAlloc.offset, oCutoutAlloc.size});
      m_oFrameAccumStats.m_uActiveCutoutCount =
          (m_vctFrameCutouts.size() > 1u) ? static_cast<uint32_t>(m_vctFrameCutouts.size() - 1u) : 0u;
    }
  }

  // Bind F3-02 global light scene SSBO at slot 2 (kPbrLightStorageSlot) for optional Lit particles.
  if (m_bHasExternalLightRange && static_cast<bool>(m_oExternalLightRange.buffer))
  {
    _roDevice.BindStorageBuffer(render::kPbrLightStorageSlot, m_oExternalLightRange);
  }
  else if (m_oLightBuffer)
  {
    const uint32_t uLightBytes = static_cast<uint32_t>(sizeof(render::SGpuLightSceneData));
    const render::RingAllocation oLightAlloc =
        _roDevice.RingAllocate(m_oLightBuffer, uLightBytes, 16u);
    if (oLightAlloc)
    {
      std::memcpy(oLightAlloc.pData, &m_oLightScene, uLightBytes);
      _roDevice.BindStorageBuffer(
          render::kPbrLightStorageSlot,
          render::BufferRange{oLightAlloc.buffer, oLightAlloc.offset, oLightAlloc.size});
    }
  }

  const bool bUseBindless = _roDevice.SupportsBindless();
  if (!bUseBindless && _bIsTransparentPass)
  {
    const render::Texture oDepthTex =
        _oDepthFallbackTexture ? _oDepthFallbackTexture : m_oFallbackWhite;
    if (oDepthTex)
    {
      _roDevice.BindTexture3D(1u, oDepthTex);
    }
  }

  SPsyParticlePushConstants oPush{};
  oPush.m_m4ViewProj = m_oCameraView.m_m4ViewProj;
  oPush.m_v4CameraRightAndProj22 = core::math::Vec4(
      m_oCameraView.m_v3CameraRight.m_fX,
      m_oCameraView.m_v3CameraRight.m_fY,
      m_oCameraView.m_v3CameraRight.m_fZ,
      m_oCameraView.m_fProj22);
  oPush.m_v4CameraUpAndProj32 = core::math::Vec4(
      m_oCameraView.m_v3CameraUp.m_fX,
      m_oCameraView.m_v3CameraUp.m_fY,
      m_oCameraView.m_v3CameraUp.m_fZ,
      m_oCameraView.m_fProj32);

  uint64_t uBoundPipelineId = 0u;
  uint64_t uBoundSlot0BufferId = 0u;
  uint64_t uBoundFallbackTexId = 0u;

  for (const SPendingBatch& roBatch : _rvctBatches)
  {
    if (roBatch.m_uParticleCount == 0u)
    {
      continue;
    }

    render::BufferRange oSlot0Range{};
    if (roBatch.m_eKind == EBatchKind::Sprite)
    {
      oSlot0Range = oSpriteRange;
    }
    else if (roBatch.m_eKind == EBatchKind::Mesh)
    {
      oSlot0Range = oMeshRange;
    }
    else
    {
      oSlot0Range = oRibbonRange;
    }
    if (!static_cast<bool>(oSlot0Range.buffer))
    {
      continue;
    }

    if (oSlot0Range.buffer.id != uBoundSlot0BufferId)
    {
      _roDevice.BindStorageBuffer(kPsyParticleStorageSlot, oSlot0Range);
      uBoundSlot0BufferId = oSlot0Range.buffer.id;
    }

    const render::Pipeline3D oPipe =
        SelectPipeline(roBatch.m_eKind, roBatch.m_eBlendMode, roBatch.m_bDoubleSided);
    if (oPipe.id != uBoundPipelineId)
    {
      _roDevice.BindPipeline3D(oPipe);
      uBoundPipelineId = oPipe.id;
    }

    if (!bUseBindless)
    {
      const render::Texture oTex =
          roBatch.m_oFallbackTexture ? roBatch.m_oFallbackTexture : m_oFallbackWhite;
      if (oTex && (oTex.id != uBoundFallbackTexId))
      {
        _roDevice.BindTexture3D(0u, oTex);
        uBoundFallbackTexId = oTex.id;
      }
    }

    oPush.m_v4CameraPosAndAlphaCutoff = core::math::Vec4(
        m_oCameraView.m_v3CameraPos.m_fX,
        m_oCameraView.m_v3CameraPos.m_fY,
        m_oCameraView.m_v3CameraPos.m_fZ,
        roBatch.m_fAlphaCutoff);
    oPush.m_uParticleOffset = roBatch.m_uParticleOffset;
    oPush.m_uParticleCount = roBatch.m_uParticleCount;
    oPush.m_uIndexCountPerSprite = roBatch.m_uIndexCountPerSprite;
    oPush.m_uDepthTextureIndex =
        (_bIsTransparentPass && roBatch.m_bSoftParticles)
            ? _uDepthBindlessIndex
            : render::kInvalidBindlessIndex;

    _roDevice.SetPushConstants(&oPush, static_cast<uint32_t>(sizeof(SPsyParticlePushConstants)));

    if (roBatch.m_eKind == EBatchKind::Sprite)
    {
      render::DrawDesc oDraw{};
      oDraw.vertices = {};
      oDraw.vertexCount = roBatch.m_uParticleCount * roBatch.m_uIndexCountPerSprite;
      oDraw.instanceCount = 1u;
      oDraw.firstVertex = 0u;
      _roDevice.Draw(oDraw);
      m_oFrameAccumStats.m_uTotalVerticesPulled += oDraw.vertexCount;
    }
    else if (roBatch.m_eKind == EBatchKind::Mesh)
    {
      if (roBatch.m_uMeshIndexCount == 0u)
      {
        continue;
      }
      render::DrawIndexedDesc oDraw{};
      oDraw.vertices = roBatch.m_oMeshVertices;
      oDraw.indices = roBatch.m_oMeshIndices;
      oDraw.indexType = render::IndexType::U32;
      oDraw.indexCount = roBatch.m_uMeshIndexCount;
      oDraw.instanceCount = roBatch.m_uParticleCount;
      oDraw.baseVertex = roBatch.m_iMeshBaseVertex;
      _roDevice.DrawIndexed(oDraw);
      ++m_oFrameAccumStats.m_uMeshBatchCount;
      m_oFrameAccumStats.m_uMeshInstanceCount += roBatch.m_uParticleCount;
    }
    else // EBatchKind::Ribbon
    {
      if (roBatch.m_uParticleCount < 2u)
      {
        continue;
      }
      const uint32_t uSegmentCount = roBatch.m_uParticleCount - 1u;
      render::DrawDesc oDraw{};
      oDraw.vertices = {};
      oDraw.vertexCount = uSegmentCount * kPsyQuadIndexCount;
      oDraw.instanceCount = 1u;
      oDraw.firstVertex = 0u;
      _roDevice.Draw(oDraw);
      m_oFrameAccumStats.m_uTotalVerticesPulled += oDraw.vertexCount;
      ++m_oFrameAccumStats.m_uRibbonBatchCount;
      m_oFrameAccumStats.m_uRibbonNodeCount += roBatch.m_uParticleCount;
      m_oFrameAccumStats.m_uRibbonSegmentCount += uSegmentCount;
    }

    if (_bIsTransparentPass)
    {
      ++m_oFrameAccumStats.m_uTransparentBatchCount;
      m_oFrameAccumStats.m_uTransparentParticleCount += roBatch.m_uParticleCount;
    }
    else
    {
      ++m_oFrameAccumStats.m_uOpaqueBatchCount;
      m_oFrameAccumStats.m_uOpaqueParticleCount += roBatch.m_uParticleCount;
    }
  }
}

} // namespace psy
