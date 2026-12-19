#pragma once

#include "scene/SceneHandles.h"

#include <type_traits>

namespace scene
{

// Reserved file extension for custom particle effect assets loaded by AssetManager (F1-03 / F5-03).
inline constexpr const char* kParticleAssetExtension = ".psy";

// ECS stub component referencing a ".psy" particle effect asset and runtime SoA emitter slot.
// Establishing this schema in Fase 1 allows scene serialization (F3-04) and editor inspection (F3-03)
// without breaking scene files when the GPU/CPU particle simulator lands in F5-03.
struct ParticleEmitter
{
  ParticleEmitterHandle m_hRuntimeEmitter = ParticleEmitterHandle::Invalid();
  ParticleEffectHandle m_hEffectAsset = ParticleEffectHandle::Invalid();
  AssetId m_uPsyAssetId = kInvalidAssetId;
  float m_fEmissionRateScale = 1.0f;
  bool m_bPlaying = true;
  bool m_bLooping = true;
};

static_assert(sizeof(ParticleEmitter) == 24,
              "scene::ParticleEmitter must remain compact (24 bytes).");
static_assert(alignof(ParticleEmitter) == 8,
              "scene::ParticleEmitter alignment must be 8 bytes.");
static_assert(std::is_trivially_copyable_v<ParticleEmitter>,
              "scene::ParticleEmitter must be trivially copyable.");
static_assert(std::is_standard_layout_v<ParticleEmitter>,
              "scene::ParticleEmitter must have standard layout for offsetof reflection.");

} // namespace scene
