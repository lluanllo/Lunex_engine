#include "stpch.h"
#include "ComponentInspectorRegistry.h"

#include "Scene/Components.h"
#include "Scene/Scene.h"

namespace Lunex {

	namespace {
		using DrawFn = void (*)(Entity, InspectorContext&);

		// Without help it is not in the Add menu
		template<typename T>
		ComponentInspector Entry(const char* name, DrawFn draw, const char* help) {
			ComponentInspector inspector;
			inspector.Name = name;
			if (help) inspector.Help = help;
			inspector.Category = UI::ComponentDrawer::CategoryOf(name);
			inspector.Has = [](Entity e) { return e.HasComponent<T>(); };
			if (help) inspector.Add = [](Entity e) { e.AddComponent<T>(); };
			inspector.Draw = draw;
			return inspector;
		}

		std::vector<ComponentInspector> Build() {
			using namespace Inspectors;
			std::vector<ComponentInspector> all = {
				Entry<TransformComponent>("Transform", DrawTransform, nullptr),
				// Rendering
				Entry<CameraComponent>("Camera", DrawCamera, "What the game sees through"),
				// (what makes its own mesh goes over it)
				Entry<NatureComponent>("Nature", DrawNature, "A plant, a rock or a crystal made in the Nature panel"),
				Entry<HairComponent>("Hair", DrawHair, "Hair, fur, feathers or grass that grows on the mesh, where its vertex groups say"),
				Entry<TerrainComponent>("Terrain", DrawTerrain, "Ground to sculpt and paint"),
				Entry<LooseGroundComponent>("Loose Ground", DrawLooseGround, "Snow, sand, ash or mud that keeps the prints of what touches it"),
				Entry<WaterComponent>("Water", DrawWater, "A lake, a river, a jet, or a spill along a curve"),
				Entry<ClothComponent>("Cloth", DrawCloth, "A flag or a curtain"),
				Entry<CableComponent>("Cable", DrawCable, "A rope or a wire that hangs between two things and can hold them"),
				Entry<MeshComponent>("Mesh Renderer", DrawMesh, "A 3D model and its material"),
				Entry<MaterialComponent>("Material", DrawMaterial, nullptr),   // comes with the mesh
				Entry<LightComponent>("Light", DrawLight, "Sun, bulb or torch"),
				Entry<ParticleSystemComponent>("Particle System", DrawParticleSystem, "Sparks, dust, rain: one emitter"),
				Entry<SpriteRendererComponent>("Sprite Renderer", DrawSpriteRenderer, "A picture in the world"),
				Entry<CircleRendererComponent>("Circle Renderer", DrawCircleRenderer, "A disc or a ring"),
				Entry<TextComponent>("Text", DrawTextRenderer, "Letters in the world"),
				Entry<GeometryNodesComponent>("Geometry Nodes", DrawGeometryNodes, "Makes or changes the mesh with nodes"),
				Entry<VolumeComponent>("Volume", DrawVolume, "Fog or smoke inside a box"),
				Entry<GasDomainComponent>("Gas Domain", DrawGasDomain, "The box where fire and smoke are simulated"),
				Entry<GasSourceComponent>("Gas Source", DrawGasSource, "Feeds fire or smoke to the domains it is in"),
				// Animation
				Entry<AnimatorComponent>("Animator", DrawAnimator, "Plays animations, or an animation graph"),
				Entry<BoneAttachmentComponent>("Bone Attachment", DrawBoneAttachment, "Goes with a bone: a weapon in a hand, a helmet"),
				Entry<RigComponent>("Rig", DrawRig, "Controls to pose a skeleton"),
				Entry<SkinWeightsComponent>("Vertex Groups", DrawSkinWeights, "Painted weights of the vertices: bones, hair, particles, cloth, nodes"),
				Entry<ArmatureComponent>("Armature", DrawArmature, "The bones to edit"),
				Entry<ShapeKeysComponent>("Shape Keys", DrawShapeKeys, "Shapes the mesh blends to: faces, muscles"),
				// Logic
				Entry<ScriptComponent>("C++ Script", DrawScript, "Behaviour written in C++"),
				Entry<BlueprintComponent>("Blueprint", DrawBlueprint, "Behaviour made with nodes"),
				Entry<BehaviorTreeComponent>("Behavior Tree", DrawBehaviorTree, "What a character decides to do"),
				Entry<SequenceComponent>("Sequence", DrawSequence, "A cutscene or an animated door"),
				Entry<GameplayTagsComponent>("Gameplay Tags", DrawGameplayTags, "Labels that scripts and triggers ask for"),
				Entry<InteractableComponent>("Interactable", DrawInteractable, "The player can use it"),
				Entry<CurveComponent>("Curve", DrawCurve, "A line drawn in the scene: a road, a rail"),
				Entry<RouteComponent>("Route", DrawRoute, "Walks along a curve, and leaves it when something happens"),
				Entry<InteractorComponent>("Interactor", DrawInteractor, "Uses what is interactable in front of it"),
				// AI
				Entry<NavAgentComponent>("Nav Agent", DrawNavAgent, "Finds its way around the level"),
				Entry<PerceptionComponent>("Perception", DrawPerception, "Sees and hears others"),
				Entry<NavMeshVolumeComponent>("Nav Mesh Volume", DrawNavMeshVolume, "The part of the level that can be walked"),
				Entry<NavModifierComponent>("Nav Modifier", DrawNavModifier, "A place that is slower, or forbidden"),
				Entry<NavLinkComponent>("Nav Link", DrawNavLink, "A jump or a ladder between two places"),
				Entry<NavObstacleComponent>("Nav Obstacle", DrawNavObstacle, "Blocks the way while it is there"),
				// Audio
				Entry<AudioSourceComponent>("Audio Source", DrawAudioSource, "A sound that comes from here"),
				Entry<AudioListenerComponent>("Audio Listener", DrawAudioListener, "The game hears from here"),
				Entry<AudioReverbZoneComponent>("Audio Zone", DrawAudioReverbZone, "Ambience and reverb of a place"),
				Entry<AudioParameterComponent>("Audio Parameter", DrawAudioParameter, "Changes sounds with the speed, the distance..."),
				Entry<FootstepsComponent>("Footsteps", DrawFootsteps, "Steps that depend on the ground"),
				Entry<MusicComponent>("Music", DrawMusic, "Music in layers that follows the game"),
				// Network
				Entry<NetworkObjectComponent>("Network Object", DrawNetworkObject, "The same for every player of the match"),
				// Interface
				Entry<DecalComponent>("Decal", DrawDecal, "A material painted over what is there: stains, cracks, signs"),
				Entry<UIElementComponent>("UI Element", DrawUIElement, "A button, a text, a picture on the screen"),
				Entry<UICanvasComponent>("UI Canvas", DrawUICanvas, "How a group of elements fits the screen"),
				// Physics
				Entry<Rigidbody3DComponent>("Rigidbody 3D", DrawRigidbody3D, "Falls, is pushed and collides"),
				Entry<BoxCollider3DComponent>("Box Collider 3D", DrawBoxCollider3D, "Collides as a box"),
				Entry<SphereCollider3DComponent>("Sphere Collider 3D", DrawSphereCollider3D, "Collides as a ball"),
				Entry<CapsuleCollider3DComponent>("Capsule Collider 3D", DrawCapsuleCollider3D, "Collides as a capsule: characters"),
				Entry<CylinderCollider3DComponent>("Cylinder Collider 3D", DrawCylinderCollider3D, "Collides as a cylinder"),
				Entry<ConeCollider3DComponent>("Cone Collider 3D", DrawConeCollider3D, "Collides as a cone"),
				Entry<MeshCollider3DComponent>("Mesh Collider 3D", DrawMeshCollider3D, "Collides with the shape of its mesh"),
				Entry<CharacterController3DComponent>("Character Controller 3D", DrawCharacterController3D, "Walks, climbs steps and jumps"),
				Entry<JointComponent>("Joint", DrawJoint, "Ties it to another body: hinge, spring, rope"),
				Entry<ForceFieldComponent>("Force Field", DrawForceField, "Wind, magnets, whirlwinds and pushes on all that moves"),
				Entry<DestructibleComponent>("Destructible", DrawDestructible, "Breaks into pieces where it is hit"),
				Entry<PostProcessZoneComponent>("Post Process Zone", DrawPostProcessZone, "Exposure, colour and effects of the image in a place"),
				Entry<RenderStyleComponent>("Render Style", DrawRenderStyle, "The look of the scene: your own light and effects over the image"),
				Entry<SoftBodyComponent>("Soft Body", DrawSoftBody, "Gives way and comes back: jelly, a cushion, a tyre"),
				Entry<RagdollComponent>("Ragdoll", DrawRagdoll, "The skeleton falls as a body"),
				Entry<Rigidbody2DComponent>("Rigidbody 2D", DrawRigidbody2D, "Falls and collides in 2D"),
				Entry<BoxCollider2DComponent>("Box Collider 2D", DrawBoxCollider2D, "Collides as a rectangle"),
				Entry<CircleCollider2DComponent>("Circle Collider 2D", DrawCircleCollider2D, "Collides as a circle"),
			};
			// A mesh added from the UI gets its material slot
			for (auto& inspector : all) if (inspector.Name == "Mesh Renderer") inspector.Add = [](Entity e) {
				e.AddComponent<MeshComponent>();
				if (!e.HasComponent<MaterialComponent>()) e.AddComponent<MaterialComponent>();
			};
			// Hair is a child of the mesh it grows on: there may be several
			for (auto& inspector : all) if (inspector.Name == "Hair") inspector.Add = [](Entity e) {
				Scene* scene = e.GetScene();
				if (!e.HasComponent<MeshComponent>() || e.GetComponent<MeshComponent>().Generated && !e.HasComponent<GeometryNodesComponent>()) { e.AddComponent<HairComponent>(); return; }
				Entity hair = scene->CreateEntity("Hair");
				scene->SetParent(hair, e);
				hair.GetComponent<TransformComponent>() = TransformComponent();
				hair.AddComponent<HairComponent>();
			};
			return all;
		}
	}

	const std::vector<ComponentInspector>& GetComponentInspectors() {
		static const std::vector<ComponentInspector> inspectors = Build();
		return inspectors;
	}

}
