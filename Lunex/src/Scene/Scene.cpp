#include "stpch.h"
#include "Scene.h"
#include "Math/Math.h"

#include "Components.h"
#include "ScriptableEntity.h"
#include "Renderer/Renderer2D.h"
#include "Renderer/Renderer3D.h"
#include "Renderer/GridRenderer.h"
#include "Renderer/SkyboxRenderer.h"
#include "RHI/RHI.h"
#include "Core/Input.h"
#include "Core/JobSystem/JobSystem.h"

#include "Scripting/ScriptingEngine.h"
#include "Physics/Physics.h"

// Scene systems
#include "Scene/Systems/PhysicsSystem2D.h"
#include "Scene/Systems/PhysicsSystem3D.h"
#include "Scene/Systems/DestructionSystem.h"
#include "Scene/Systems/SoftBodySystem.h"
#include "Scene/Systems/WaterSystem.h"
#include "Scene/Systems/CharacterSystem3D.h"
#include "Scene/Systems/ScriptSystem.h"
#include "Scene/Systems/SceneRenderSystem.h"
#include "Scene/Systems/AnimationSystem.h"
#include "Scene/Systems/BoneAttachmentSystem.h"
#include "Scene/Systems/ParticleSystem.h"
#include "Scene/Systems/BlueprintSystem.h"
#include "Scene/Systems/GameplaySystem.h"
#include "Scene/Systems/BehaviorSystem.h"
#include "Scene/Systems/SequenceSystem.h"
#include "Scene/Systems/NavigationSystem.h"
#include "Scene/Systems/RouteSystem.h"
#include "Scene/Systems/FootstepSystem.h"
#include "Scene/Systems/NetworkSystem.h"
#include "Scene/Systems/PluginSystem.h"
#include "Scene/Systems/PerceptionSystem.h"
#include "Scene/Systems/ClothSystem.h"
#include "Scene/Systems/CableSystem.h"
#include "Scene/Systems/GeometryNodesSystem.h"
#include "Scene/Systems/NatureSystem.h"
#include "Scene/Systems/HairSystem.h"
#include "Scene/Systems/TerrainSystem.h"
#include "Scene/Systems/VolumeSystem.h"
#include "Scene/Systems/DecalSystem.h"
#include "Scene/Systems/ForceFieldSystem.h"
#include "Scene/Systems/LooseGroundSystem.h"
#include "Scene/Systems/GasSystem.h"
#include "Scene/Systems/RagdollSystem.h"
#include "Scene/Systems/UISystem.h"
#include "Scene/Systems/AudioSystem.h"
#include "Core/FrameProfiler.h"

#include <glm/glm.hpp>
#include <GLFW/glfw3.h>

#include "Entity.h"

namespace Lunex {

	Scene::Scene() {
		// Initialize scene context
		m_Context.Registry = &m_Registry;
		m_Context.OwningScene = this;
		m_Context.Mode = SceneMode::Edit;
		m_Registry.on_construct<IDComponent>().connect<&Scene::RememberID>(*this);
		m_Registry.on_destroy<IDComponent>().connect<&Scene::ForgetID>(*this);
		
		InitializeSystems();
	}

	Scene::~Scene() {
		// Shutdown all systems (they handle their own cleanup)
		ShutdownSystems();
	}
	
	// ========================================================================
	// SYSTEM MANAGEMENT
	// ========================================================================
	
	void Scene::InitializeSystems() {
		// Create and attach systems in priority order
		// Note: Systems are stored sorted by priority
		
		// Terrain (priority: 45) - sculpted heightfields into meshes, before the geometry nodes read them
		auto terrain = std::make_unique<TerrainSystem>();
		terrain->OnAttach(m_Context);
		m_Systems.push_back(std::move(terrain));

		// Nature (priority: 50) - plants and rocks, before the geometry nodes that may take them
		auto nature = std::make_unique<NatureSystem>();
		nature->OnAttach(m_Context);
		m_Systems.push_back(std::move(nature));

		// Hair (priority: 460) - on the skin of other meshes, once they have their pose
		auto hair = std::make_unique<HairSystem>();
		hair->OnAttach(m_Context);
		m_Systems.push_back(std::move(hair));

		// Geometry Nodes (priority: 50) - procedural meshes, before physics and rendering read them
		auto geometryNodes = std::make_unique<GeometryNodesSystem>();
		geometryNodes->OnAttach(m_Context);
		m_Systems.push_back(std::move(geometryNodes));

		// Contacts and interaction (priority: 95) - before the scripts and blueprints that hear about them
		auto gameplay = std::make_unique<GameplaySystem>();
		gameplay->OnAttach(m_Context);
		m_Systems.push_back(std::move(gameplay));

		// Perception (priority: 96) - what the AI sees and hears, before its trees
		auto perception = std::make_unique<PerceptionSystem>();
		perception->OnAttach(m_Context);
		m_Systems.push_back(std::move(perception));

		// Behavior trees (priority: 97) - before the scripts that do their tasks
		auto behavior = std::make_unique<BehaviorSystem>();
		behavior->OnAttach(m_Context);
		m_Systems.push_back(std::move(behavior));

		// Cinematics (priority: 150) - after the scripts, before what moves with physics. Their cameras (450) once all has moved
		auto sequences = std::make_unique<SequenceSystem>();
		sequences->OnAttach(m_Context);
		m_Systems.push_back(std::move(sequences));
		auto sequenceCameras = std::make_unique<SequenceCameraSystem>();
		sequenceCameras->OnAttach(m_Context);
		m_Systems.push_back(std::move(sequenceCameras));

		// The project's plugins (priority: 99) - just before the scripts
		auto plugins = std::make_unique<PluginSystem>();
		plugins->OnAttach(m_Context);
		m_Systems.push_back(std::move(plugins));

		// Multiplayer (priority: 90 what arrived, 480 what changed)
		auto networkReceive = std::make_unique<NetworkReceiveSystem>();
		networkReceive->OnAttach(m_Context);
		m_Systems.push_back(std::move(networkReceive));
		auto networkSend = std::make_unique<NetworkSendSystem>();
		networkSend->OnAttach(m_Context);
		m_Systems.push_back(std::move(networkSend));

		// Routes (priority: 160) - after the scripts, before navigation and characters take what they ask
		auto routes = std::make_unique<RouteSystem>();
		routes->OnAttach(m_Context);
		m_Systems.push_back(std::move(routes));

		// Navigation agents (priority: 170) - after the scripts and trees that send them, before characters and physics
		auto navigation = std::make_unique<NavigationSystem>();
		navigation->OnAttach(m_Context);
		m_Systems.push_back(std::move(navigation));

		// Script System (priority: 100)
		auto scriptSystem = std::make_unique<ScriptSystem>();
		scriptSystem->OnAttach(m_Context);
		m_Systems.push_back(std::move(scriptSystem));
		
		// Physics 2D System (priority: 200)
		auto physics2D = std::make_unique<PhysicsSystem2D>();
		physics2D->OnAttach(m_Context);
		m_Systems.push_back(std::move(physics2D));
		
		// Characters (priority: 190) - between scripts and the physics step
		auto characters = std::make_unique<CharacterSystem3D>();
		characters->OnAttach(m_Context);
		m_Systems.push_back(std::move(characters));

		// Physics 3D System (priority: 200)
		auto physics3D = std::make_unique<PhysicsSystem3D>();
		physics3D->OnAttach(m_Context);
		m_Systems.push_back(std::move(physics3D));
		
		// Destruction (priority: 210) - what broke in the physics step
		auto destruction = std::make_unique<DestructionSystem>();
		destruction->OnAttach(m_Context);
		m_Systems.push_back(std::move(destruction));

		// Soft bodies (priority: 212) - they move inside of the physics step
		auto softBodies = std::make_unique<SoftBodySystem>();
		softBodies->OnAttach(m_Context);
		m_Systems.push_back(std::move(softBodies));

		// Water (priority: 213) - its surface moves inside of the physics step, and pushes what is in it
		auto water = std::make_unique<WaterSystem>();
		water->OnAttach(m_Context);
		m_Systems.push_back(std::move(water));

		// Snow and sand (priority: 214) - inside of the physics step too: what is on it sinks
		auto loose = std::make_unique<LooseGroundSystem>();
		loose->OnAttach(m_Context);
		m_Systems.push_back(std::move(loose));

		// Force fields (priority: 199) - what they push moves in the step that follows
		auto fields = std::make_unique<ForceFieldSystem>();
		fields->OnAttach(m_Context);
		m_Systems.push_back(std::move(fields));

		// Volumes (priority: 300) - the noise of smoke and clouds drifts while playing
		auto volumes = std::make_unique<VolumeSystem>();
		volumes->OnAttach(m_Context);
		m_Systems.push_back(std::move(volumes));

		// Gas (priority: 300) - the time of fire, smoke and explosions
		auto gas = std::make_unique<GasSystem>();
		gas->OnAttach(m_Context);
		m_Systems.push_back(std::move(gas));

		// Animation System (priority: 300) - after scripts/physics, before rendering
		auto animationSystem = std::make_unique<AnimationSystem>();
		animationSystem->OnAttach(m_Context);
		m_Systems.push_back(std::move(animationSystem));

		// Blueprint System (priority: 100) - visual scripts, next to the C++ scripts
		auto blueprintSystem = std::make_unique<BlueprintSystem>();
		blueprintSystem->OnAttach(m_Context);
		m_Systems.push_back(std::move(blueprintSystem));

		// Particle System (priority: 300) - after physics so physics particles follow their bodies
		auto particleSystem = std::make_unique<ParticleSystem>();
		particleSystem->OnAttach(m_Context);
		m_Systems.push_back(std::move(particleSystem));

		// Cloth System (priority: 300) - after physics: collides with the stepped bodies
		auto clothSystem = std::make_unique<ClothSystem>();
		clothSystem->OnAttach(m_Context);
		m_Systems.push_back(std::move(clothSystem));

		// Cable System (priority: 300) - after physics: hangs from the stepped bodies
		auto cableSystem = std::make_unique<CableSystem>();
		cableSystem->OnAttach(m_Context);
		m_Systems.push_back(std::move(cableSystem));

		// Ragdoll System (priority: 350) - after the animation has sampled the pose of the frame
		auto ragdollSystem = std::make_unique<RagdollSystem>();
		ragdollSystem->OnAttach(m_Context);
		m_Systems.push_back(std::move(ragdollSystem));

		// Bone attachments (priority: 360) - after the pose of the frame is final
		auto attachments = std::make_unique<BoneAttachmentSystem>();
		attachments->OnAttach(m_Context);
		m_Systems.push_back(std::move(attachments));

		// Footsteps (priority: 460) - after the animation and what moves entities, before the sounds
		auto footsteps = std::make_unique<FootstepSystem>();
		footsteps->OnAttach(m_Context);
		m_Systems.push_back(std::move(footsteps));

		// Decals (priority: 470) - their materials, and the marks that the game leaves
		auto decals = std::make_unique<DecalSystem>();
		decals->OnAttach(m_Context);
		m_Systems.push_back(std::move(decals));

		auto audioSystem = std::make_unique<AudioSystem>();
		audioSystem->OnAttach(m_Context);
		m_Systems.push_back(std::move(audioSystem));

		// Render System (priority: 1000)
		auto renderSystem = std::make_unique<SceneRenderSystem>();
		renderSystem->OnAttach(m_Context);
		m_Systems.push_back(std::move(renderSystem));
		
		// Sort systems by priority
		std::sort(m_Systems.begin(), m_Systems.end(),
			[](const std::unique_ptr<ISceneSystem>& a, const std::unique_ptr<ISceneSystem>& b) {
				return static_cast<uint32_t>(a->GetPriority()) < static_cast<uint32_t>(b->GetPriority());
			});
		
		LNX_LOG_TRACE("Scene systems initialized ({0} systems)", m_Systems.size());
	}
	
	void Scene::ShutdownSystems() {
		// Shutdown in reverse order
		for (auto it = m_Systems.rbegin(); it != m_Systems.rend(); ++it) {
			(*it)->OnDetach();
		}
		m_Systems.clear();
	}
	
	void Scene::UpdateSystems(Timestep ts, SceneMode mode) {
		for (auto& system : m_Systems) {
			if (system->IsEnabled() && system->IsActiveInMode(mode)) {
				ProfileScope scope(system->GetName().c_str());
				system->OnUpdate(ts, mode);
			}
		}
	}
	
	void Scene::UpdateSystemsUnlessPaused(Timestep ts, SceneMode mode) {
		if (!m_Paused) { UpdateSystems(ts, mode); return; }
		if (m_PendingSteps > 0) {
			--m_PendingSteps;
			UpdateSystems(Timestep(mode == SceneMode::Play ? s_TimeScale / 60.0f : 1.0f / 60.0f), mode);
			return;
		}
		UpdateSystems(Timestep(0.0f), SceneMode::Paused);
	}

	void Scene::DispatchEvent(const SceneSystemEvent& event) {
		// Dispatch to context listeners
		m_Context.DispatchEvent(event);
		
		// Dispatch to each system
		for (auto& system : m_Systems) {
			system->OnSceneEvent(event);
		}
	}

	// ...existing code for CopyComponent templates...

	template<typename... Component>
	static void CopyComponent(entt::registry& dst, entt::registry& src, const std::unordered_map<UUID, entt::entity>& enttMap) {
		([&]()
			{
				// (backwards, like the entities: a view goes from the last one added to the first)
				auto view = src.view<Component>();
				for (auto it = view.rbegin(); it != view.rend(); ++it) {
					const entt::entity srcEntity = *it;
					entt::entity dstEntity = enttMap.at(src.get<IDComponent>(srcEntity).ID);

					auto& srcComponent = src.get<Component>(srcEntity);
					dst.emplace_or_replace<Component>(dstEntity, srcComponent);
				}
			}(), ...);
	}

	template<typename... Component>
	static void CopyComponent(ComponentGroup<Component...>, entt::registry& dst, entt::registry& src, const std::unordered_map<UUID, entt::entity>& enttMap) {
		CopyComponent<Component...>(dst, src, enttMap);
	}

	template<typename... Component>
	static void CopyComponentIfExists(Entity dst, Entity src) {
		([&]()
			{
				if (src.HasComponent<Component>())
				dst.AddOrReplaceComponent<Component>(src.GetComponent<Component>());
			}(), ...);
	}

	template<typename... Component>
	static void CopyComponentIfExists(ComponentGroup<Component...>, Entity dst, Entity src) {
		CopyComponentIfExists<Component...>(dst, src);
	}

	Ref<Scene> Scene::Copy(Ref<Scene> other) {
		Ref<Scene> newScene = CreateRef<Scene>();
		newScene->m_World = other->m_World;

		newScene->m_Context.ViewportWidth = other->m_Context.ViewportWidth;
		newScene->m_Context.ViewportHeight = other->m_Context.ViewportHeight;

		auto& srcSceneRegistry = other->m_Registry;
		auto& dstSceneRegistry = newScene->m_Registry;
		std::unordered_map<UUID, entt::entity> enttMap;

		// Create entities in new scene, in the order they were created: running, everything goes in the order it
		// has while editing and in the exported game
		auto idView = srcSceneRegistry.view<IDComponent>();
		for (auto it = idView.rbegin(); it != idView.rend(); ++it) {
			const entt::entity e = *it;
			UUID uuid = srcSceneRegistry.get<IDComponent>(e).ID;
			const auto& name = srcSceneRegistry.get<TagComponent>(e).Tag;
			Entity newEntity = newScene->CreateEntityWithUUID(uuid, name);
			enttMap[uuid] = (entt::entity)newEntity;
		}

		// Copy components (except IDComponent and TagComponent)
		CopyComponent(AllComponents{}, dstSceneRegistry, srcSceneRegistry, enttMap);

		return newScene;
	}

	Entity Scene::CreateEntity(const std::string& name) {
		return CreateEntityWithUUID(UUID(), name);
	}

	Entity Scene::CreateEntityWithUUID(UUID uuid, const std::string& name) {
		Entity entity = { m_Registry.create(), this };
		entity.AddComponent<IDComponent>(uuid);
		entity.AddComponent<TransformComponent>();
		auto& tag = entity.AddComponent<TagComponent>();
		tag.Tag = name.empty() ? "Entity" : name;
		
		// Dispatch entity created event
		DispatchEvent(SceneSystemEvent::EntityCreated(entity, uuid));

		return entity;
	}

	void Scene::DestroyEntity(Entity entity) {
		// Dispatch event before destruction
		UUID uuid = entity.GetUUID();
		DispatchEvent(SceneSystemEvent::EntityDestroyed(entity, uuid));
		
		// The OnDestroy of a script may have destroyed it already
		if (m_Registry.valid(entity)) m_Registry.destroy(entity);
	}

	bool Scene::DestroySome(std::chrono::steady_clock::time_point until) {
		auto entities = m_Registry.view<IDComponent>();
		while (!entities.empty()) {
			m_Registry.destroy(entities.front());
			if (std::chrono::steady_clock::now() >= until) return entities.empty();
		}
		return true;
	}

	PreloadStep Scene::PreloadSystems(std::string* who) {
		m_Preloaded.resize(m_Systems.size(), false);
		bool waiting = false;
		for (size_t i = 0; i < m_Systems.size(); i++) {
			if (m_Preloaded[i] || !m_Systems[i]->IsEnabled()) continue;
			switch (m_Systems[i]->OnPreload()) {
				case PreloadStep::Done:    m_Preloaded[i] = true; break;
				case PreloadStep::More:    if (who) *who = m_Systems[i]->GetName(); return PreloadStep::More;
				case PreloadStep::Waiting: waiting = true; break;
			}
		}
		return waiting ? PreloadStep::Waiting : PreloadStep::Done;
	}

	void Scene::OnRuntimeStart() {
		m_Context.Mode = SceneMode::Play;
		s_TimeScale = 1.0f;
		s_QuitRequested = false;
		
		for (auto& system : m_Systems) if (system->IsEnabled()) system->OnRuntimePrepare(SceneMode::Play);

		// Start all systems (Script, Physics2D, Physics3D, Render)
		for (auto& system : m_Systems) {
			if (system->IsEnabled()) {
				system->OnRuntimeStart(SceneMode::Play);
			}
		}
	}

	void Scene::OnRuntimeStop() {
		Input::SetCursorLocked(false);
		// Stop all systems
		for (auto& system : m_Systems) {
			system->OnRuntimeStop();
		}
		
		m_Context.Mode = SceneMode::Edit;
	}

	void Scene::OnSimulationStart() {
		m_Context.Mode = SceneMode::Simulate;
		
		for (auto& system : m_Systems) if (system->IsEnabled()) system->OnRuntimePrepare(SceneMode::Simulate);

		// Start all systems
		for (auto& system : m_Systems) {
			if (system->IsEnabled()) {
				system->OnRuntimeStart(SceneMode::Simulate);
			}
		}
	}

	void Scene::OnSimulationStop() {
		// Stop all systems
		for (auto& system : m_Systems) {
			system->OnRuntimeStop();
		}
		
		m_Context.Mode = SceneMode::Edit;
	}

	void Scene::OnUpdateRuntime(Timestep ts) {
		Input::BeginFrame();
		// Update all systems (Script, Physics2D, Physics3D)
		UpdateSystemsUnlessPaused(Timestep(std::min(static_cast<float>(ts), kMaxFrameTime) * s_TimeScale), SceneMode::Play);

		// Get render system and render with runtime camera
		Camera* mainCamera = nullptr;
		glm::mat4 cameraTransform;
		{
			auto view = m_Registry.view<TransformComponent, CameraComponent>();
			for (auto entity : view) {
				auto [transform, camera] = view.get<TransformComponent, CameraComponent>(entity);

				if (camera.Primary) {
					mainCamera = &camera.Camera;
					cameraTransform = GetCameraTransform(Entity{ entity, this });   // (it may be the child of a character)
					break;
				}
			}
		}

		if (mainCamera) {
			// Use SceneRenderSystem for runtime rendering
			if (auto* renderSystem = GetSystem<SceneRenderSystem>()) {
				renderSystem->RenderSceneRuntime(*mainCamera, cameraTransform);
			}
		}
	}

	void Scene::OnUpdateSimulation(Timestep ts, EditorCamera& camera) {
		// Update all systems (Physics2D, Physics3D - Scripts not active in Simulate)
		UpdateSystemsUnlessPaused(Timestep(std::min(static_cast<float>(ts), kMaxFrameTime)), SceneMode::Simulate);
		
		// Use SceneRenderSystem for editor rendering
		if (auto* renderSystem = GetSystem<SceneRenderSystem>()) {
			renderSystem->RenderScene(camera);
		}
	}

	void Scene::OnUpdateEditor(Timestep ts, EditorCamera& camera) {
		// Update systems (only those active in Edit mode)
		UpdateSystems(ts, SceneMode::Edit);
		
		// Use SceneRenderSystem for editor rendering
		if (auto* renderSystem = GetSystem<SceneRenderSystem>()) {
			renderSystem->RenderScene(camera);
		}
	}

	void Scene::OnViewportResize(uint32_t width, uint32_t height) {
		m_Context.ViewportWidth = width;
		m_Context.ViewportHeight = height;
		
		// Dispatch viewport resize event
		DispatchEvent(SceneSystemEvent::ViewportResized(width, height));

		// Resize our non-FixedAspectRatio cameras (not before the viewport has a size: 0/0 aspect)
		if (width == 0 || height == 0) return;
		auto view = m_Registry.view<CameraComponent>();
		for (auto entity : view) {
			auto& cameraComponent = view.get<CameraComponent>(entity);
			if (!cameraComponent.FixedAspectRatio)
				cameraComponent.Camera.SetViewportSize(width, height);
		}
	}

	Entity Scene::GetPrimaryCameraEntity() {
		auto view = m_Registry.view<CameraComponent>();
		for (auto entity : view) {
			const auto& camera = view.get<CameraComponent>(entity);
			if (camera.Primary)
				return Entity{ entity, this };
		}
		return {};
	}

	bool Scene::IsHidden(entt::entity entity) {
		if (m_Registry.view<HiddenComponent>().empty()) return false;
		const bool running = m_Context.Mode != SceneMode::Edit;
		Entity e{ entity, this };
		for (int depth = 0; e && depth < 64; depth++, e = GetParent(e))
			if (e.HasComponent<HiddenComponent>() && (!running || e.GetComponent<HiddenComponent>().InGame)) return true;
		return false;
	}

	void Scene::SetHidden(Entity entity, bool hidden, bool inGame) {
		if (!entity) return;
		if (hidden) entity.AddOrReplaceComponent<HiddenComponent>().InGame = inGame;
		else if (entity.HasComponent<HiddenComponent>()) entity.RemoveComponent<HiddenComponent>();
	}

	void Scene::SetPrimaryCamera(Entity camera) {
		if (!camera || !camera.HasComponent<CameraComponent>()) return;
		for (auto entity : m_Registry.view<CameraComponent>()) m_Registry.get<CameraComponent>(entity).Primary = false;
		camera.GetComponent<CameraComponent>().Primary = true;
	}

	// ========================================
	// LEGACY PHYSICS FUNCTIONS (DEPRECATED - Now handled by PhysicsSystem2D/3D)
	// These are kept for backwards compatibility but are no longer called
	// ========================================

	void Scene::OnPhysics2DStart() {
		// DEPRECATED: Physics initialization is now handled by PhysicsSystem2D
		LNX_LOG_WARN("Scene::OnPhysics2DStart is deprecated - use PhysicsSystem2D");
	}

	void Scene::OnPhysics2DStop() {
		// DEPRECATED: Physics cleanup is now handled by PhysicsSystem2D
		LNX_LOG_WARN("Scene::OnPhysics2DStop is deprecated - use PhysicsSystem2D");
	}
	
	void Scene::OnPhysics3DStart() {
		// DEPRECATED: Physics initialization is now handled by PhysicsSystem3D
		LNX_LOG_WARN("Scene::OnPhysics3DStart is deprecated - use PhysicsSystem3D");
	}

	void Scene::OnPhysics3DStop() {
		// DEPRECATED: Physics cleanup is now handled by PhysicsSystem3D
		LNX_LOG_WARN("Scene::OnPhysics3DStop is deprecated - use PhysicsSystem3D");
	}

	void Scene::RenderScene(EditorCamera& camera) {
		// DEPRECATED: Rendering is now handled by SceneRenderSystem
		// This function is kept for backwards compatibility
		if (auto* renderSystem = GetSystem<SceneRenderSystem>()) {
			renderSystem->RenderScene(camera);
		}
	}

	Entity Scene::DuplicateEntity(Entity entity) {
		if (!entity)
			return {};
		return DuplicateEntityWithParent(entity, GetParent(entity));
	}

	Entity Scene::DuplicateEntityWithParent(Entity entity, Entity newParent) {
		if (!entity)
			return {};

		Entity newEntity = CreateEntity(entity.GetName());
		CopyComponentIfExists(AllComponents{}, newEntity, entity);
		if (newEntity.HasComponent<RelationshipComponent>())
			newEntity.GetComponent<RelationshipComponent>() = RelationshipComponent{};

		// Same place under the (new) parent: SetParent keeps world positions, the copy keeps the local one
		if (newParent) {
			const TransformComponent local = newEntity.GetComponent<TransformComponent>();
			SetParent(newEntity, newParent);
			newEntity.GetComponent<TransformComponent>() = local;
		}

		// Children (copied first: the list changes while they are duplicated)
		if (entity.HasComponent<RelationshipComponent>()) {
			const std::vector<UUID> children = entity.GetComponent<RelationshipComponent>().ChildrenIDs;
			for (UUID childUUID : children)
				if (Entity child = GetEntityByUUID(childUUID))
					DuplicateEntityWithParent(child, newEntity);
		}
		return newEntity;
	}

	// ========================================
	// COMPONENT ADDED CALLBACKS
	// ========================================

	template<typename T>
	void Scene::OnComponentAdded(Entity entity, T& component) {
		static_assert(sizeof(T) == 0);
	}

	template<>
	void Scene::OnComponentAdded<IDComponent>(Entity entity, IDComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<TransformComponent>(Entity entity, TransformComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<CameraComponent>(Entity entity, CameraComponent& component) {
		if (m_Context.ViewportWidth > 0 && m_Context.ViewportHeight > 0)
			component.Camera.SetViewportSize(m_Context.ViewportWidth, m_Context.ViewportHeight);
	}

	template<>
	void Scene::OnComponentAdded<SpriteRendererComponent>(Entity entity, SpriteRendererComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<CircleRendererComponent>(Entity entity, CircleRendererComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<TextComponent>(Entity entity, TextComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<TagComponent>(Entity entity, TagComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<NativeScriptComponent>(Entity entity, NativeScriptComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<Rigidbody2DComponent>(Entity entity, Rigidbody2DComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<BoxCollider2DComponent>(Entity entity, BoxCollider2DComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<CircleCollider2DComponent>(Entity entity, CircleCollider2DComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<MeshComponent>(Entity entity, MeshComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<MaterialComponent>(Entity entity, MaterialComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<LightComponent>(Entity entity, LightComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<TextureComponent>(Entity entity, TextureComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<ScriptComponent>(Entity entity, ScriptComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<Rigidbody3DComponent>(Entity entity, Rigidbody3DComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<BoxCollider3DComponent>(Entity entity, BoxCollider3DComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<SphereCollider3DComponent>(Entity entity, SphereCollider3DComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<CapsuleCollider3DComponent>(Entity entity, CapsuleCollider3DComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<MeshCollider3DComponent>(Entity entity, MeshCollider3DComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<CylinderCollider3DComponent>(Entity entity, CylinderCollider3DComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<ConeCollider3DComponent>(Entity entity, ConeCollider3DComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<CharacterController3DComponent>(Entity entity, CharacterController3DComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<RelationshipComponent>(Entity entity, RelationshipComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<EnvironmentComponent>(Entity entity, EnvironmentComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<AnimatorComponent>(Entity entity, AnimatorComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<BoneAttachmentComponent>(Entity entity, BoneAttachmentComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<RigComponent>(Entity entity, RigComponent& component) {
		// The rig works on the animator's pose
		if (!entity.HasComponent<AnimatorComponent>()) entity.AddComponent<AnimatorComponent>();
	}

	template<>
	void Scene::OnComponentAdded<SkinWeightsComponent>(Entity entity, SkinWeightsComponent& component) {
		// Empty: the AnimationSystem fills it from the model's own weights on its next update
	}

	template<>
	void Scene::OnComponentAdded<ShapeKeysComponent>(Entity entity, ShapeKeysComponent& component) {
		// Empty: the AnimationSystem lists the model's shapes on its next update
	}

	template<>
	void Scene::OnComponentAdded<ArmatureComponent>(Entity entity, ArmatureComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<GroupComponent>(Entity entity, GroupComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<ParticleSystemComponent>(Entity entity, ParticleSystemComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<BlueprintComponent>(Entity entity, BlueprintComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<NatureComponent>(Entity entity, NatureComponent& component) {
		// What it shows goes through the mesh component
		if (!entity.HasComponent<MeshComponent>()) entity.AddComponent<MeshComponent>();
	}

	template<>
	void Scene::OnComponentAdded<HairComponent>(Entity entity, HairComponent& component) {
		if (!entity.HasComponent<MeshComponent>()) entity.AddComponent<MeshComponent>();
		if (!entity.HasComponent<MaterialComponent>()) entity.AddComponent<MaterialComponent>();
	}

	template<>
	void Scene::OnComponentAdded<GeometryNodesComponent>(Entity entity, GeometryNodesComponent& component) {
		// The graph's result is shown through the mesh component
		if (!entity.HasComponent<MeshComponent>()) entity.AddComponent<MeshComponent>();
	}

	template<>
	void Scene::OnComponentAdded<TerrainComponent>(Entity entity, TerrainComponent& component) {
		// The terrain is drawn through the Mesh / Material components
		if (!entity.HasComponent<MeshComponent>()) entity.AddComponent<MeshComponent>();
		if (!entity.HasComponent<MaterialComponent>()) entity.AddComponent<MaterialComponent>();
	}

	template<>
	void Scene::OnComponentAdded<VolumeComponent>(Entity entity, VolumeComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<GasDomainComponent>(Entity entity, GasDomainComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<GasSourceComponent>(Entity entity, GasSourceComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<DestructibleComponent>(Entity entity, DestructibleComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<SoftBodyComponent>(Entity entity, SoftBodyComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<RenderStyleComponent>(Entity entity, RenderStyleComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<WaterComponent>(Entity entity, WaterComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<DecalComponent>(Entity entity, DecalComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<PostProcessZoneComponent>(Entity entity, PostProcessZoneComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<ForceFieldComponent>(Entity entity, ForceFieldComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<LooseGroundComponent>(Entity entity, LooseGroundComponent& component) {
		// It is seen through the Mesh / Material components
		if (!entity.HasComponent<MeshComponent>()) entity.AddComponent<MeshComponent>();
		if (!entity.HasComponent<MaterialComponent>()) entity.AddComponent<MaterialComponent>();
	}

	template<>
	void Scene::OnComponentAdded<RagdollComponent>(Entity entity, RagdollComponent& component) {
		// The pose it moves is the animator's
		if (!entity.HasComponent<AnimatorComponent>()) entity.AddComponent<AnimatorComponent>();
	}

	template<>
	void Scene::OnComponentAdded<ClothComponent>(Entity entity, ClothComponent& component) {
		// The simulated mesh is shown through the Mesh / Material components
		if (!entity.HasComponent<MeshComponent>()) entity.AddComponent<MeshComponent>();
		if (!entity.HasComponent<MaterialComponent>()) entity.AddComponent<MaterialComponent>();
	}

	template<>
	void Scene::OnComponentAdded<CableComponent>(Entity entity, CableComponent& component) {
		// Its tube is shown through the Mesh / Material components
		if (!entity.HasComponent<MeshComponent>()) entity.AddComponent<MeshComponent>();
		if (!entity.HasComponent<MaterialComponent>()) entity.AddComponent<MaterialComponent>();
	}

	template<>
	void Scene::OnComponentAdded<JointComponent>(Entity entity, JointComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<UIElementComponent>(Entity entity, UIElementComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<UICanvasComponent>(Entity entity, UICanvasComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<GameplayTagsComponent>(Entity entity, GameplayTagsComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<InteractableComponent>(Entity entity, InteractableComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<InteractorComponent>(Entity entity, InteractorComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<BehaviorTreeComponent>(Entity entity, BehaviorTreeComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<SequenceComponent>(Entity entity, SequenceComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<HiddenComponent>(Entity entity, HiddenComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<PrefabLinkComponent>(Entity entity, PrefabLinkComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<NavMeshVolumeComponent>(Entity entity, NavMeshVolumeComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<NavModifierComponent>(Entity entity, NavModifierComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<NavLinkComponent>(Entity entity, NavLinkComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<NavObstacleComponent>(Entity entity, NavObstacleComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<NavAgentComponent>(Entity entity, NavAgentComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<CurveComponent>(Entity entity, CurveComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<FootstepsComponent>(Entity entity, FootstepsComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<RouteComponent>(Entity entity, RouteComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<PerceptionComponent>(Entity entity, PerceptionComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<AudioSourceComponent>(Entity entity, AudioSourceComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<AudioListenerComponent>(Entity entity, AudioListenerComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<AudioReverbZoneComponent>(Entity entity, AudioReverbZoneComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<AudioParameterComponent>(Entity entity, AudioParameterComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<MusicComponent>(Entity entity, MusicComponent& component) {
	}

	template<>
	void Scene::OnComponentAdded<NetworkObjectComponent>(Entity entity, NetworkObjectComponent& component) {
	}

	// ========================================
	// ENTITY HIERARCHY (Parent-Child)
	// ========================================

	Entity Scene::GetEntityByUUID(UUID uuid) {
		const auto found = m_ByID.find(uuid);
		return found == m_ByID.end() ? Entity{} : Entity{ found->second, this };
	}

	void Scene::RememberID(entt::registry& registry, entt::entity entity) {
		m_ByID[registry.get<IDComponent>(entity).ID] = entity;
	}

	void Scene::ForgetID(entt::registry& registry, entt::entity entity) {
		const auto found = m_ByID.find(registry.get<IDComponent>(entity).ID);
		if (found != m_ByID.end() && found->second == entity) m_ByID.erase(found);
	}

	void Scene::SetParent(Entity child, Entity parent) {
		if (!child || child == parent)
			return;

		if (parent && IsAncestorOf(child, parent))
			return;

		UUID childUUID = child.GetComponent<IDComponent>().ID;

		const glm::mat4 childWorld = GetWorldTransform(child);

		RemoveParent(child);

		if (!child.HasComponent<RelationshipComponent>()) {
			child.AddComponent<RelationshipComponent>();
		}

		auto& childRel = child.GetComponent<RelationshipComponent>();

		if (parent) {
			if (!parent.HasComponent<RelationshipComponent>()) {
				parent.AddComponent<RelationshipComponent>();
			}

			UUID parentUUID = parent.GetComponent<IDComponent>().ID;
			childRel.SetParent(parentUUID);
			
			auto& parentRel = parent.GetComponent<RelationshipComponent>();
			parentRel.AddChild(childUUID);

			// It stays where it was in the world
			SetWorldTransform(child, childWorld);
			
			// Dispatch hierarchy event
			DispatchEvent(SceneSystemEvent::ParentChanged(child, parent, childUUID, parentUUID));
		}
	}

	void Scene::RemoveParent(Entity child) {
		if (!child || !child.HasComponent<RelationshipComponent>())
			return;

		auto& childRel = child.GetComponent<RelationshipComponent>();
		
		if (!childRel.HasParent())
			return;

		const glm::mat4 childWorld = GetWorldTransform(child);

		UUID childUUID = child.GetComponent<IDComponent>().ID;
		UUID parentUUID = childRel.ParentID;

		Entity parent = GetEntityByUUID(parentUUID);
		if (parent && parent.HasComponent<RelationshipComponent>()) {
			parent.GetComponent<RelationshipComponent>().RemoveChild(childUUID);
		}

		childRel.ClearParent();

		// It stays where it was in the world
		SetWorldTransform(child, childWorld);
	}

	Entity Scene::GetParent(Entity entity) {
		if (!entity || !entity.HasComponent<RelationshipComponent>())
			return Entity{};

		auto& rel = entity.GetComponent<RelationshipComponent>();
		if (!rel.HasParent())
			return Entity{};

		return GetEntityByUUID(rel.ParentID);
	}

	std::vector<Entity> Scene::GetChildren(Entity entity) {
		std::vector<Entity> children;

		if (!entity || !entity.HasComponent<RelationshipComponent>())
			return children;

		auto& rel = entity.GetComponent<RelationshipComponent>();
		for (UUID childUUID : rel.ChildrenIDs) {
			Entity child = GetEntityByUUID(childUUID);
			if (child) {
				children.push_back(child);
			}
		}

		return children;
	}

	bool Scene::IsAncestorOf(Entity potentialAncestor, Entity entity) {
		if (!potentialAncestor || !entity)
			return false;

		Entity current = GetParent(entity);
		while (current) {
			if (current == potentialAncestor)
				return true;
			current = GetParent(current);
		}

		return false;
	}

	bool Scene::IsEntityValid(Entity entity) const {
		return entity && entity.GetScene() == this && m_Registry.valid(static_cast<entt::entity>(entity));
	}

	glm::mat4 Scene::GetWorldTransform(Entity entity) {
		if (!entity || !entity.HasComponent<TransformComponent>())
			return glm::mat4(1.0f);
		
		auto& transform = entity.GetComponent<TransformComponent>();
		glm::mat4 localTransform = transform.GetTransform();
		
		Entity parent = GetParent(entity);
		if (parent && parent.HasComponent<TransformComponent>())
			return GetWorldTransform(parent) * localTransform;
		
		return localTransform;
	}

	namespace {
		// From the world into the space of an entity's parent. False: no parent, or one scaled to nothing
		bool WorldToParent(Scene& scene, Entity entity, glm::mat4& out) {
			Entity parent = scene.GetParent(entity);
			if (!parent || !parent.HasComponent<TransformComponent>()) return false;
			const glm::mat4 world = scene.GetWorldTransform(parent);
			if (std::abs(glm::determinant(glm::mat3(world))) < 1e-12f) return false;
			out = glm::inverse(world);
			return true;
		}
	}

	void Scene::SetWorldTransform(Entity entity, const glm::mat4& world) {
		if (!entity || !entity.HasComponent<TransformComponent>()) return;
		glm::mat4 toParent(1.0f);
		const glm::mat4 local = WorldToParent(*this, entity, toParent) ? toParent * world : world;
		auto& tc = entity.GetComponent<TransformComponent>();

		// Only moved: its angles and scale stay exactly as they were written
		const glm::mat4 current = tc.GetTransform();
		bool turned = false;
		for (int c = 0; c < 3; c++)
			for (int r = 0; r < 3; r++) turned |= std::abs(local[c][r] - current[c][r]) > 1e-6f;
		if (!turned) { tc.Translation = glm::vec3(local[3]); return; }

		// A mirrored entity stays mirrored along the same axes
		const glm::vec3 sign(tc.Scale.x < 0.0f ? -1.0f : 1.0f, tc.Scale.y < 0.0f ? -1.0f : 1.0f, tc.Scale.z < 0.0f ? -1.0f : 1.0f);
		glm::vec3 translation, rotation, scale;
		if (!Math::DecomposeTransform(glm::scale(local, sign), translation, rotation, scale)) return;
		tc.Translation = translation;
		tc.Rotation = rotation;
		tc.Scale = scale * sign;
	}

	TransformComponent Scene::GetWorldPose(Entity entity) {
		if (!entity || !entity.HasComponent<TransformComponent>()) return {};
		const TransformComponent& local = entity.GetComponent<TransformComponent>();
		if (!GetParent(entity)) return local;
		TransformComponent pose;
		if (!Math::DecomposeTransform(GetWorldTransform(entity), pose.Translation, pose.Rotation, pose.Scale)) return local;
		return pose;
	}

	void Scene::SetWorldPosition(Entity entity, const glm::vec3& position) {
		if (!entity || !entity.HasComponent<TransformComponent>()) return;
		glm::mat4 toParent(1.0f);
		entity.GetComponent<TransformComponent>().Translation =
			WorldToParent(*this, entity, toParent) ? glm::vec3(toParent * glm::vec4(position, 1.0f)) : position;
	}

	void Scene::SetWorldPose(Entity entity, const glm::vec3& position, const glm::quat& rotation) {
		if (!entity || !entity.HasComponent<TransformComponent>()) return;
		SetWorldPosition(entity, position);
		Entity parent = GetParent(entity);
		const glm::quat inherited = parent ? glm::quat(GetWorldPose(parent).Rotation) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
		entity.GetComponent<TransformComponent>().Rotation = glm::eulerAngles(glm::normalize(glm::inverse(inherited) * rotation));
	}

	glm::mat4 Scene::GetCameraTransform(Entity camera) {
		glm::mat4 world = GetWorldTransform(camera);
		for (int i = 0; i < 3; i++) {
			const float length = glm::length(glm::vec3(world[i]));
			world[i] = length > 1e-6f ? world[i] / length : glm::mat4(1.0f)[i];
		}
		return world;
	}

} // namespace Lunex