#pragma once

#include "ecs/Registry.h"
#include "scene/AudioComponents.h"
#include "scene/MeshRenderer.h"
#include "scene/ParticleEmitter.h"
#include "scene/SceneHandles.h"
#include "scene/Transform.h"

namespace scene
{

// Registers all Fase 1 scene ECS component types and their RTTI-free ECS_FIELD reflection schemas
// into _rRegistry so they are immediately usable by views, CCommandBuffer, Editor Inspector (F3-03),
// and JSON Scene Serialization (F3-04):
// - Transform
// - MeshRenderer
// - ParticleEmitter (".psy" stub)
// - AudioSource
// - AudioListener
void RegisterSceneComponents(ecs::CRegistry& _rRegistry);

} // namespace scene
