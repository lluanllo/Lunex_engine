#include "stpch.h"
#include "ComponentInspectorRegistry.h"

#include "Scene/Components.h"

namespace Lunex {

	namespace {
		using DrawFn = void (*)(Entity, InspectorContext&);

		template<typename T>
		ComponentInspector Entry(const char* name, DrawFn draw, bool addable = true) {
			ComponentInspector inspector;
			inspector.Name = name;
			inspector.Category = UI::ComponentDrawer::CategoryOf(name);
			inspector.Has = [](Entity e) { return e.HasComponent<T>(); };
			if (addable) inspector.Add = [](Entity e) { e.AddComponent<T>(); };
			inspector.Draw = draw;
			return inspector;
		}

		std::vector<ComponentInspector> Build() {
			using namespace Inspectors;
			std::vector<ComponentInspector> all = {
				Entry<TransformComponent>("Transform", DrawTransform, false),
				// Rendering
				Entry<CameraComponent>("Camera", DrawCamera),
				Entry<MeshComponent>("Mesh Renderer", DrawMesh),
				Entry<MaterialComponent>("Material", DrawMaterial, false),   // comes with the mesh
				Entry<LightComponent>("Light", DrawLight),
				Entry<ParticleSystemComponent>("Particle System", DrawParticleSystem),
				Entry<SpriteRendererComponent>("Sprite Renderer", DrawSpriteRenderer),
				Entry<CircleRendererComponent>("Circle Renderer", DrawCircleRenderer),
				Entry<TextComponent>("Text", DrawTextRenderer),
				Entry<GeometryNodesComponent>("Geometry Nodes", DrawGeometryNodes),
				Entry<TerrainComponent>("Terrain", DrawTerrain),
				Entry<VolumeComponent>("Volume", DrawVolume),
				Entry<GasDomainComponent>("Gas Domain", DrawGasDomain),
				Entry<GasSourceComponent>("Gas Source", DrawGasSource),
				// Animation
				Entry<AnimatorComponent>("Animator", DrawAnimator),
				Entry<RigComponent>("Rig", DrawRig),
				Entry<SkinWeightsComponent>("Skin Weights", DrawSkinWeights),
				Entry<ArmatureComponent>("Armature", DrawArmature),
				Entry<ShapeKeysComponent>("Shape Keys", DrawShapeKeys),
				// Logic
				Entry<ScriptComponent>("C++ Script", DrawScript),
				Entry<BlueprintComponent>("Blueprint", DrawBlueprint),
				Entry<BehaviorTreeComponent>("Behavior Tree", DrawBehaviorTree),
				Entry<SequenceComponent>("Sequence", DrawSequence),
				Entry<GameplayTagsComponent>("Gameplay Tags", DrawGameplayTags),
				Entry<InteractableComponent>("Interactable", DrawInteractable),
				Entry<CurveComponent>("Curve", DrawCurve),
				Entry<RouteComponent>("Route", DrawRoute),
				Entry<InteractorComponent>("Interactor", DrawInteractor),
				// AI
				Entry<NavAgentComponent>("Nav Agent", DrawNavAgent),
				Entry<PerceptionComponent>("Perception", DrawPerception),
				Entry<NavMeshVolumeComponent>("Nav Mesh Volume", DrawNavMeshVolume),
				Entry<NavModifierComponent>("Nav Modifier", DrawNavModifier),
				Entry<NavLinkComponent>("Nav Link", DrawNavLink),
				Entry<NavObstacleComponent>("Nav Obstacle", DrawNavObstacle),
				// Audio
				Entry<AudioSourceComponent>("Audio Source", DrawAudioSource),
				Entry<AudioListenerComponent>("Audio Listener", DrawAudioListener),
				Entry<AudioReverbZoneComponent>("Audio Zone", DrawAudioReverbZone),
				Entry<AudioParameterComponent>("Audio Parameter", DrawAudioParameter),
				Entry<FootstepsComponent>("Footsteps", DrawFootsteps),
				Entry<MusicComponent>("Music", DrawMusic),
				// Network
				Entry<NetworkObjectComponent>("Network Object", DrawNetworkObject),
				// Interface
				Entry<UIElementComponent>("UI Element", DrawUIElement),
				Entry<UICanvasComponent>("UI Canvas", DrawUICanvas),
				// Physics
				Entry<Rigidbody3DComponent>("Rigidbody 3D", DrawRigidbody3D),
				Entry<BoxCollider3DComponent>("Box Collider 3D", DrawBoxCollider3D),
				Entry<SphereCollider3DComponent>("Sphere Collider 3D", DrawSphereCollider3D),
				Entry<CapsuleCollider3DComponent>("Capsule Collider 3D", DrawCapsuleCollider3D),
				Entry<CylinderCollider3DComponent>("Cylinder Collider 3D", DrawCylinderCollider3D),
				Entry<ConeCollider3DComponent>("Cone Collider 3D", DrawConeCollider3D),
				Entry<MeshCollider3DComponent>("Mesh Collider 3D", DrawMeshCollider3D),
				Entry<CharacterController3DComponent>("Character Controller 3D", DrawCharacterController3D),
				Entry<JointComponent>("Joint", DrawJoint),
				Entry<ClothComponent>("Cloth", DrawCloth),
				Entry<RagdollComponent>("Ragdoll", DrawRagdoll),
				Entry<Rigidbody2DComponent>("Rigidbody 2D", DrawRigidbody2D),
				Entry<BoxCollider2DComponent>("Box Collider 2D", DrawBoxCollider2D),
				Entry<CircleCollider2DComponent>("Circle Collider 2D", DrawCircleCollider2D),
			};
			// A mesh added from the UI gets its material slot
			for (auto& inspector : all) if (inspector.Name == "Mesh Renderer") inspector.Add = [](Entity e) {
				e.AddComponent<MeshComponent>();
				if (!e.HasComponent<MaterialComponent>()) e.AddComponent<MaterialComponent>();
			};
			return all;
		}
	}

	const std::vector<ComponentInspector>& GetComponentInspectors() {
		static const std::vector<ComponentInspector> inspectors = Build();
		return inspectors;
	}

}
