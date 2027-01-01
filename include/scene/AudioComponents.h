#pragma once

#include "scene/SceneHandles.h"

#include <cstdint>
#include <type_traits>

namespace scene
{

// ECS component describing a 2D or 3D spatialized sound emitter synchronized with IAudioBackend.
struct AudioSource
{
  AudioClipHandle m_hClip = AudioClipHandle::Invalid();
  AudioSourceHandle m_hRuntimeSource = AudioSourceHandle::Invalid();
  AssetId m_uClipAssetId = kInvalidAssetId;
  float m_fVolume = 1.0f;
  float m_fPitch = 1.0f;
  float m_fMinDistance = 1.0f;
  float m_fMaxDistance = 50.0f;
  bool m_bLooping = false;
  bool m_bSpatialized = true;
  bool m_bPlayOnAwake = false;
  uint8_t m_uBus = 1u;              // Maps to audio::EAudioBus (1 = SFX by default)
  uint8_t m_uAttenuationModel = 1u; // Maps to audio::EAudioAttenuationModel (1 = InverseDistanceClamped)
  bool m_bStreaming = false;
  bool m_bPersistentAcrossScenes = false;
  bool m_bEnableHrtf = false;
};

static_assert(sizeof(AudioSource) == 40,
              "scene::AudioSource must remain compact (40 bytes).");
static_assert(alignof(AudioSource) == 8,
              "scene::AudioSource alignment must be 8 bytes.");
static_assert(std::is_trivially_copyable_v<AudioSource>,
              "scene::AudioSource must be trivially copyable.");
static_assert(std::is_standard_layout_v<AudioSource>,
              "scene::AudioSource must have standard layout for offsetof reflection.");

// ECS component marking the active spatial audio listener entity (typically attached to a Camera).
struct AudioListener
{
  float m_fMasterVolume = 1.0f;
  bool m_bActive = true;
};

static_assert(sizeof(AudioListener) == 8,
              "scene::AudioListener must remain compact (8 bytes).");
static_assert(alignof(AudioListener) == 4,
              "scene::AudioListener alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<AudioListener>,
              "scene::AudioListener must be trivially copyable.");
static_assert(std::is_standard_layout_v<AudioListener>,
              "scene::AudioListener must have standard layout for offsetof reflection.");

} // namespace scene
