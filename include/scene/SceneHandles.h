#pragma once

#include "core/containers/Handle.h"

#include <cstdint>
#include <type_traits>

namespace scene
{

// 64-bit virtual asset path hash identifier shared across scene components and AssetManager (F1-03).
using AssetId = uint64_t;
inline constexpr AssetId kInvalidAssetId = 0ull;

// Strongly-typed tag structs for 32-bit generational subsystem handles (20-bit index + 12-bit generation).
struct MeshTag
{
};

struct MaterialTag
{
};

struct TextureTag
{
};

struct PhysicsBodyTag
{
};

struct ParticleEmitterTag
{
};

struct ParticleEffectTag
{
};

struct AudioClipTag
{
};

struct AudioSourceTag
{
};

struct SkeletonTag
{
};

struct AnimationClipTag
{
};

struct PrefabTag
{
};

struct UiFontTag
{
};

// 32-bit generational resource and runtime handles stored inside POD ECS components.
// Heavy data lives in subsystem-owned SoA / ResourcePool tables, never directly in ECS components.
using MeshHandle = core::containers::Handle<MeshTag>;
using MaterialHandle = core::containers::Handle<MaterialTag>;
using TextureHandle = core::containers::Handle<TextureTag>;
using PhysicsBodyHandle = core::containers::Handle<PhysicsBodyTag>;
using ParticleEmitterHandle = core::containers::Handle<ParticleEmitterTag>;
using ParticleEffectHandle = core::containers::Handle<ParticleEffectTag>;
using AudioClipHandle = core::containers::Handle<AudioClipTag>;
using AudioSourceHandle = core::containers::Handle<AudioSourceTag>;
using SkeletonHandle = core::containers::Handle<SkeletonTag>;
using AnimationClipHandle = core::containers::Handle<AnimationClipTag>;
using PrefabHandle = core::containers::Handle<PrefabTag>;
using UiFontHandle = core::containers::Handle<UiFontTag>;

static_assert(sizeof(MeshHandle) == 4 && alignof(MeshHandle) == 4,
              "scene::MeshHandle must be a 4-byte generational handle.");
static_assert(sizeof(MaterialHandle) == 4 && alignof(MaterialHandle) == 4,
              "scene::MaterialHandle must be a 4-byte generational handle.");
static_assert(sizeof(TextureHandle) == 4 && alignof(TextureHandle) == 4,
              "scene::TextureHandle must be a 4-byte generational handle.");
static_assert(sizeof(PhysicsBodyHandle) == 4 && alignof(PhysicsBodyHandle) == 4,
              "scene::PhysicsBodyHandle must be a 4-byte generational handle.");
static_assert(sizeof(ParticleEmitterHandle) == 4 && alignof(ParticleEmitterHandle) == 4,
              "scene::ParticleEmitterHandle must be a 4-byte generational handle.");
static_assert(sizeof(ParticleEffectHandle) == 4 && alignof(ParticleEffectHandle) == 4,
              "scene::ParticleEffectHandle must be a 4-byte generational handle.");
static_assert(sizeof(AudioClipHandle) == 4 && alignof(AudioClipHandle) == 4,
              "scene::AudioClipHandle must be a 4-byte generational handle.");
static_assert(sizeof(AudioSourceHandle) == 4 && alignof(AudioSourceHandle) == 4,
              "scene::AudioSourceHandle must be a 4-byte generational handle.");
static_assert(sizeof(SkeletonHandle) == 4 && alignof(SkeletonHandle) == 4,
              "scene::SkeletonHandle must be a 4-byte generational handle.");
static_assert(sizeof(AnimationClipHandle) == 4 && alignof(AnimationClipHandle) == 4,
              "scene::AnimationClipHandle must be a 4-byte generational handle.");
static_assert(sizeof(PrefabHandle) == 4 && alignof(PrefabHandle) == 4,
              "scene::PrefabHandle must be a 4-byte generational handle.");
static_assert(sizeof(UiFontHandle) == 4 && alignof(UiFontHandle) == 4,
              "scene::UiFontHandle must be a 4-byte generational handle.");

static_assert(std::is_trivially_copyable_v<MeshHandle> && std::is_standard_layout_v<MeshHandle>,
              "scene::MeshHandle must remain trivially copyable and standard-layout.");
static_assert(std::is_trivially_copyable_v<MaterialHandle> && std::is_standard_layout_v<MaterialHandle>,
              "scene::MaterialHandle must remain trivially copyable and standard-layout.");
static_assert(std::is_trivially_copyable_v<TextureHandle> && std::is_standard_layout_v<TextureHandle>,
              "scene::TextureHandle must remain trivially copyable and standard-layout.");
static_assert(std::is_trivially_copyable_v<PhysicsBodyHandle> && std::is_standard_layout_v<PhysicsBodyHandle>,
              "scene::PhysicsBodyHandle must remain trivially copyable and standard-layout.");
static_assert(std::is_trivially_copyable_v<ParticleEmitterHandle> &&
                  std::is_standard_layout_v<ParticleEmitterHandle>,
              "scene::ParticleEmitterHandle must remain trivially copyable and standard-layout.");
static_assert(std::is_trivially_copyable_v<ParticleEffectHandle> &&
                  std::is_standard_layout_v<ParticleEffectHandle>,
              "scene::ParticleEffectHandle must remain trivially copyable and standard-layout.");
static_assert(std::is_trivially_copyable_v<AudioClipHandle> && std::is_standard_layout_v<AudioClipHandle>,
              "scene::AudioClipHandle must remain trivially copyable and standard-layout.");
static_assert(std::is_trivially_copyable_v<AudioSourceHandle> &&
                  std::is_standard_layout_v<AudioSourceHandle>,
              "scene::AudioSourceHandle must remain trivially copyable and standard-layout.");
static_assert(std::is_trivially_copyable_v<SkeletonHandle> &&
                  std::is_standard_layout_v<SkeletonHandle>,
              "scene::SkeletonHandle must remain trivially copyable and standard-layout.");
static_assert(std::is_trivially_copyable_v<AnimationClipHandle> &&
                  std::is_standard_layout_v<AnimationClipHandle>,
              "scene::AnimationClipHandle must remain trivially copyable and standard-layout.");
static_assert(std::is_trivially_copyable_v<PrefabHandle> &&
                  std::is_standard_layout_v<PrefabHandle>,
              "scene::PrefabHandle must remain trivially copyable and standard-layout.");
static_assert(std::is_trivially_copyable_v<UiFontHandle> &&
                  std::is_standard_layout_v<UiFontHandle>,
              "scene::UiFontHandle must remain trivially copyable and standard-layout.");

} // namespace scene
