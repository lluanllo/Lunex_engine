#pragma once

/**
 * @file ComponentSerializerEntries.h
 * @brief One factory per serializable component, grouped by the file that implements them.
 * Only ComponentSerializers.cpp, which puts them in file order, includes this.
 */

#include "ComponentSerializer.h"

namespace Lunex::ComponentSerializers::Entries {

	// CoreComponentSerializers.cpp
	ComponentSerializer Tag();
	ComponentSerializer Transform();
	ComponentSerializer Group();
	ComponentSerializer Hidden();
	ComponentSerializer PrefabLink();
	ComponentSerializer Relationship();

	// RenderComponentSerializers.cpp
	ComponentSerializer Camera();
	ComponentSerializer SpriteRenderer();
	ComponentSerializer CircleRenderer();
	ComponentSerializer Text();
	ComponentSerializer Mesh();
	ComponentSerializer GeometryNodes();
	ComponentSerializer Nature();
	ComponentSerializer Hair();
	ComponentSerializer Terrain();
	ComponentSerializer Volume();
	ComponentSerializer GasDomain();
	ComponentSerializer GasSource();
	ComponentSerializer Curve();
	ComponentSerializer Route();
	ComponentSerializer Footsteps();
	ComponentSerializer Material();
	ComponentSerializer Light();
	ComponentSerializer Texture();
	ComponentSerializer Environment();
	ComponentSerializer ParticleSystem();

	// PhysicsComponentSerializers.cpp
	ComponentSerializer Rigidbody2D();
	ComponentSerializer BoxCollider2D();
	ComponentSerializer CircleCollider2D();
	ComponentSerializer Rigidbody3D();
	ComponentSerializer BoxCollider3D();
	ComponentSerializer SphereCollider3D();
	ComponentSerializer CapsuleCollider3D();
	ComponentSerializer MeshCollider3D();
	ComponentSerializer CylinderCollider3D();
	ComponentSerializer ConeCollider3D();
	ComponentSerializer CharacterController3D();
	ComponentSerializer Cloth();
	ComponentSerializer Cable();
	ComponentSerializer Destructible();
	ComponentSerializer SoftBody();
	ComponentSerializer Water();
	ComponentSerializer Field();
	ComponentSerializer Decal();
	ComponentSerializer LooseGround();
	ComponentSerializer RenderStyle();
	ComponentSerializer PostProcessZone();
	ComponentSerializer Ragdoll();
	ComponentSerializer Joint();

	// GameplayComponentSerializers.cpp
	ComponentSerializer Blueprint();
	ComponentSerializer Script();
	ComponentSerializer Animator();
	ComponentSerializer BoneAttachment();
	ComponentSerializer Rig();
	ComponentSerializer SkinWeights();
	ComponentSerializer ShapeKeys();
	ComponentSerializer Armature();
	ComponentSerializer UIElement();
	ComponentSerializer UICanvas();
	ComponentSerializer GameplayTags();
	ComponentSerializer Interactable();
	ComponentSerializer Interactor();
	ComponentSerializer BehaviorTree();
	ComponentSerializer Sequence();
	ComponentSerializer NavMeshVolume();
	ComponentSerializer NavModifier();
	ComponentSerializer NavLink();
	ComponentSerializer NavObstacle();
	ComponentSerializer NavAgent();
	ComponentSerializer Perception();
	ComponentSerializer AudioSource();
	ComponentSerializer AudioListener();
	ComponentSerializer AudioReverbZone();
	ComponentSerializer AudioParameter();
	ComponentSerializer Music();
	ComponentSerializer NetworkObject();

}
