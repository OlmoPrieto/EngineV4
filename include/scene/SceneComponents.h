#pragma once

#include "ecs/Registry.h"
#include "scene/AudioComponents.h"
#include "scene/Light.h"
#include "scene/MeshRenderer.h"
#include "scene/ParticleEmitter.h"
#include "scene/RigidBody.h"
#include "scene/SceneHandles.h"
#include "scene/SkinnedMeshRenderer.h"
#include "scene/Transform.h"

namespace scene
{

// Registers all scene ECS component types and their RTTI-free ECS_FIELD reflection schemas
// into _rRegistry so they are immediately usable by views, CCommandBuffer, Editor Inspector,
// LightSyncSystem (F3-02), PhysicsWorld sync (F4-04a), SkinningSystem (F5-02), and JSON
// Scene Serialization:
// - Transform
// - MeshRenderer
// - SkinnedMeshRenderer (skeletal GPU skinning F5-02)
// - Light (Directional / Point)
// - RigidBody (PhysicsBodyHandle link to physics::CPhysicsWorld)
// - ParticleEmitter (".psy" stub)
// - AudioSource
// - AudioListener
void RegisterSceneComponents(ecs::CRegistry& _rRegistry);

} // namespace scene
