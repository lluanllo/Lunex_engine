#pragma once

/**
 * @file Components.h
 * @brief Every component of the scene. Each area lives in its own header under
 * Scene/Components/; include one of them when only that area is needed.
 */

#include "Scene/Components/CoreComponents.h"
#include "Scene/Components/RenderComponents.h"
#include "Scene/Components/MeshComponents.h"
#include "Scene/Components/GeometryComponents.h"
#include "Scene/Components/TerrainComponents.h"
#include "Scene/Components/VolumeComponents.h"
#include "Scene/Components/GasComponents.h"
#include "Scene/Components/PhysicsComponents.h"
#include "Scene/Components/CableComponent.h"
#include "Scene/Components/ScriptComponents.h"
#include "Scene/Components/AnimationComponents.h"
#include "Scene/Components/ParticleComponents.h"
#include "Scene/Components/DestructionComponents.h"
#include "Scene/Components/SoftBodyComponents.h"
#include "Scene/Components/WaterComponents.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/ForceFieldComponent.h"
#include "Scene/Components/PostProcessZoneComponent.h"
#include "Scene/Components/LooseGroundComponent.h"
#include "Scene/Components/StyleComponents.h"
#include "Scene/Components/InterfaceComponents.h"
#include "Scene/Components/GameplayComponents.h"
#include "Scene/Components/AIComponents.h"
#include "Scene/Components/NavigationComponents.h"
#include "Scene/Components/RouteComponents.h"
#include "Scene/Components/FootstepComponents.h"
#include "Scene/Components/CinematicComponents.h"
#include "Scene/Components/AudioComponents.h"
#include "Scene/Components/NetworkComponents.h"
#include "Scene/Components/NatureComponents.h"
#include "Scene/Components/HairComponent.h"

namespace Lunex {

	template<typename... Component>
	struct ComponentGroup
	{
	};

	using AllComponents =
		ComponentGroup<TransformComponent, SpriteRendererComponent,
		CircleRendererComponent, CameraComponent, NativeScriptComponent,
		Rigidbody2DComponent, BoxCollider2DComponent, CircleCollider2DComponent,
		Rigidbody3DComponent, BoxCollider3DComponent, SphereCollider3DComponent, 
		CapsuleCollider3DComponent, CylinderCollider3DComponent, ConeCollider3DComponent,
		MeshCollider3DComponent, CharacterController3DComponent,
		MeshComponent, MaterialComponent, LightComponent, TextureComponent, ScriptComponent,
		RelationshipComponent, EnvironmentComponent, AnimatorComponent, BoneAttachmentComponent, RigComponent, SkinWeightsComponent, ShapeKeysComponent, ArmatureComponent, GroupComponent,
		ParticleSystemComponent, BlueprintComponent, ClothComponent, CableComponent, JointComponent, RagdollComponent, DestructibleComponent, SoftBodyComponent, WaterComponent, ForceFieldComponent, LooseGroundComponent, DecalComponent, RenderStyleComponent, PostProcessZoneComponent, UIElementComponent, UICanvasComponent,
		GameplayTagsComponent, InteractableComponent, InteractorComponent, BehaviorTreeComponent, SequenceComponent, HiddenComponent, PrefabLinkComponent,
		NavMeshVolumeComponent, NavModifierComponent, NavLinkComponent, NavObstacleComponent, NavAgentComponent, PerceptionComponent,
		AudioSourceComponent, AudioListenerComponent, AudioReverbZoneComponent, AudioParameterComponent, MusicComponent, NetworkObjectComponent, TextComponent, GeometryNodesComponent, NatureComponent, HairComponent, TerrainComponent, VolumeComponent, GasDomainComponent, GasSourceComponent, CurveComponent, RouteComponent, FootstepsComponent>;
}
