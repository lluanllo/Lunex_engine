#pragma once

/**
 * @file Scene.h
 * @brief Main scene class with system orchestration
 * 
 * Scene is the container for entities and systems.
 * Systems (Physics, Rendering, Scripting) are modular and pluggable.
 */

#include "Core/Timestep.h"
#include <chrono>
#include "Core/UUID.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Core/SceneMode.h"
#include "Scene/Core/SceneEvents.h"
#include "Scene/Core/ISceneSystem.h"
#include "Scene/Camera/EditorCamera.h"

#include "entt.hpp"

#include "../Box2D/include/box2d/box2d.h"

#include <unordered_map>
#include <memory>
#include <vector>

namespace Lunex {
	class Entity;
	class ScriptingEngine;
	struct TransformComponent;
	
	// Forward declare systems
	class PhysicsSystem2D;
	class PhysicsSystem3D;
	class ScriptSystem;
	class SceneRenderSystem;
	
	class Scene {
		public:
			Scene();
			~Scene();
			
			static Ref<Scene> Copy(Ref<Scene> other);
			// Which world this is: another for every scene, the same for its copies (Play). What is learned about a
			// world over the frames (bounced light...) is forgotten when it changes
			UUID GetWorld() const { return m_World; }
			
			// ========== ENTITY MANAGEMENT ==========
			Entity CreateEntity(const std::string& name = std::string());
			Entity CreateEntityWithUUID(UUID uuid, const std::string& name = std::string());
			void DestroyEntity(Entity entity);
			// Copy of the entity and its children, next to it (same parent). Returns the copy
			Entity DuplicateEntity(Entity entity);
			
			// ========== RUNTIME LIFECYCLE ==========
			// A scene that stopped, destroyed little by little: until then (one entity at least). True: it is empty
			bool DestroySome(std::chrono::steady_clock::time_point until);
			// A step of what its systems can do before it starts (SceneLoader)
			PreloadStep PreloadSystems(std::string* who = nullptr);   // who: the system that worked
			void OnRuntimeStart();
			void OnRuntimeStop();
			
			void OnSimulationStart();
			void OnSimulationStop();
			
			// ========== UPDATE ==========
			void OnUpdateRuntime(Timestep ts);
			void OnUpdateSimulation(Timestep ts, EditorCamera& camera);
			void OnUpdateEditor(Timestep ts, EditorCamera& camera);
			void OnViewportResize(uint32_t width, uint32_t height);

			// Editor pause of Play / Simulate: the scene keeps its state and is still drawn,
			// nothing advances. StepFrame advances one frame (1/60 s) while paused
			void SetPaused(bool paused) { m_Paused = paused; }
			bool IsPaused() const { return m_Paused; }
			void StepFrame() { ++m_PendingSteps; }
			
			// ========== ENTITY HIERARCHY ==========
			void SetParent(Entity child, Entity parent);
			void RemoveParent(Entity child);
			Entity GetParent(Entity entity);
			std::vector<Entity> GetChildren(Entity entity);
			bool IsAncestorOf(Entity potentialAncestor, Entity entity);
			Entity GetEntityByUUID(UUID uuid);

			// Game time: 0 = paused. Back to 1 whenever a game starts
			static void SetTimeScale(float scale) { s_TimeScale = scale < 0.0f ? 0.0f : scale; }
			static float GetTimeScale() { return s_TimeScale; }
			// The most game time one frame can take: a long frame (compiling scripts, loading) does not make the game jump
			static constexpr float kMaxFrameTime = 1.0f / 3.0f;
			// The running game asked to end (menu "Quit")
			static void RequestQuit() { s_QuitRequested = true; }
			static bool ConsumeQuitRequest() { const bool q = s_QuitRequested; s_QuitRequested = false; return q; }
			static inline float s_TimeScale = 1.0f;
			static inline bool s_QuitRequested = false;

			// A child inherits the position, rotation and scale of its parent
			glm::mat4 GetWorldTransform(Entity entity);
			// Sets the local transform so that the entity ends at this world transform
			void SetWorldTransform(Entity entity, const glm::mat4& world);
			// The same as position, rotation and scale. For an entity without a parent, its own values untouched
			TransformComponent GetWorldPose(Entity entity);
			void SetWorldPosition(Entity entity, const glm::vec3& position);
			// (its scale stays as it is)
			void SetWorldPose(Entity entity, const glm::vec3& position, const glm::quat& rotation);
			// To look through it: its inverse is the view matrix, so without the scale it may inherit
			glm::mat4 GetCameraTransform(Entity camera);
			bool IsEntityValid(Entity entity) const;
			// Not drawn: it or one of its parents has a HiddenComponent. Running (Play, Simulate, the game),
			// only the ones with InGame count
			bool IsHidden(entt::entity entity);
			// The entity's own HiddenComponent (not its parents'). hidden false removes it, whatever it was;
			// inGame false hides only while editing
			void SetHidden(Entity entity, bool hidden, bool inGame = true);
			
			Entity GetPrimaryCameraEntity();
			// The camera the game is seen through (the others stop being primary)
			void SetPrimaryCamera(Entity camera);
			
			// ========== SYSTEM ACCESS ==========
			
			/**
			 * @brief Get a system by type
			 */
			template<typename T>
			T* GetSystem() {
				for (auto& system : m_Systems) {
					if (T* typed = dynamic_cast<T*>(system.get())) {
						return typed;
					}
				}
				return nullptr;
			}
			
			/**
			 * @brief Get the scene context
			 */
			SceneContext& GetContext() { return m_Context; }
			const SceneContext& GetContext() const { return m_Context; }
			
			/**
			 * @brief Get current scene mode
			 */
			SceneMode GetMode() const { return m_Context.Mode; }
			
			/**
			 * @brief Dispatch a scene event to all systems
			 */
			void DispatchEvent(const SceneSystemEvent& event);
			
			// ========== ENTITY QUERIES ==========
			template<typename... Components>
			auto GetAllEntitiesWith() {
				return m_Registry.view<Components...>();
			}
			
		private:
			template<typename T>
			void OnComponentAdded(Entity entity, T& component);
			
			// ========== LEGACY PHYSICS (to be migrated) ==========
			void OnPhysics2DStart();
			void OnPhysics2DStop();
			
			void OnPhysics3DStart();
			void OnPhysics3DStop();
			
			void RenderScene(EditorCamera& camera);
			
			Entity DuplicateEntityWithParent(Entity entity, Entity newParent);
			
			// ========== SYSTEM MANAGEMENT ==========
			void InitializeSystems();
			void ShutdownSystems();
			void UpdateSystems(Timestep ts, SceneMode mode);
			// Runs the systems of this mode, or only the paused ones while the editor holds the scene
			void UpdateSystemsUnlessPaused(Timestep ts, SceneMode mode);
			
		private:
			// The entity of every ID, kept by the registry's signals: parents are looked up for every entity drawn.
			// Before the registry: it outlives it
			std::unordered_map<UUID, entt::entity> m_ByID;
			void RememberID(entt::registry& registry, entt::entity entity);
			void ForgetID(entt::registry& registry, entt::entity entity);
			entt::registry m_Registry;
			SceneContext m_Context;
			UUID m_World;
			bool m_Paused = false;
			uint32_t m_PendingSteps = 0;
			
			// Scene systems (ordered by priority)
			std::vector<std::unique_ptr<ISceneSystem>> m_Systems;
			std::vector<bool> m_Preloaded;    // by system: OnPreload said Done
			
			friend class Entity;
			friend class SceneSerializer;
			friend class SceneHierarchyPanel;
			friend class ScriptingEngine;
			friend class PhysicsSystem2D;
			friend class PhysicsSystem3D;
			friend class ScriptSystem;
			friend class SceneRenderSystem;
	};
}
