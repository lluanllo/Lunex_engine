#pragma once

#include "Core/Core.h"
#include "Navigation/NavMesh.h"
#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class dtCrowd;

namespace Lunex {

	/**
	 * @class NavigationSystem
	 * @brief The navigation mesh of the scene and the agents that walk on it.
	 *
	 * In Play mode: loads the baked mesh (or makes it), makes and moves the holes of the obstacles,
	 * and moves the Nav Agents with DetourCrowd, after the scripts and before the characters and
	 * physics. In the editor: the mesh that was baked, to see it.
	 */
	class NavigationSystem : public ISceneSystem {
	public:
		NavigationSystem();
		~NavigationSystem() override;

		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		PreloadStep OnPreload() override;
		void OnRuntimePrepare(SceneMode mode) override;
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(170); }

		// The mesh: the one of the game, or in the editor the baked one (loaded the first time)
		Navigation::NavMesh* GetNavMesh();
		// Makes the mesh from the scene now. With a path: saves it there (Bake)
		Navigation::BuildStats Build(const std::string& savePath = {});
		void ForgetMesh();   // the next GetNavMesh loads it again

		// ---- Agents (Play mode) ----
		enum class AgentState { Idle = 0, Moving, Arrived, Failed, OffMesh };
		struct AgentInfo {
			AgentState State = AgentState::Idle;
			glm::vec3 Target{ 0.0f }, Velocity{ 0.0f };
			float Remaining = 0.0f;          // along the way
			std::vector<glm::vec3> Corners;  // the next corners of its way
		};
		static NavigationSystem* Of(Scene& scene);
		bool MoveAgent(Entity entity, const glm::vec3& target);
		void StopAgent(Entity entity);
		// Over the Speed of the component while it is not 0 (routes)
		void SetSpeedOverride(Entity entity, float speed);
		bool GetAgent(Entity entity, AgentInfo& info);
		void WarpAgent(Entity entity, const glm::vec3& position);
		bool IsAgentOnMesh(Entity entity);

		// For the editor: obstacles and agents drawn
		struct DebugAgent { glm::vec3 Position, Target; std::vector<glm::vec3> Corners; float Radius; bool Moving; };
		void GetDebugAgents(std::vector<DebugAgent>& out);
		std::vector<Navigation::NavBox> GetHoles() const;

	private:
		struct Agent;
		struct Obstacle;
		bool Prepare();
		void UpdateObstacles(float dt);
		void SyncAgents();
		void ApplyAgents(float dt);
		Agent* Register(Entity entity);
		void Unregister(entt::entity entity);
		void Configure(Agent& agent, Entity entity);
		std::string BakedPath() const;

		std::unique_ptr<Navigation::NavMesh> m_Mesh;
		bool m_Tried = false;              // to load or make it
		struct Making;
		std::shared_ptr<Making> m_Making;  // the whole mesh, on a worker (OnPreload)
		void TakeMade(bool wait);
		std::optional<uint64_t> m_MadeFor; // InputSignature of the scene it was made ahead for, until the game asks for the mesh
		bool m_Carved = false;             // the holes the obstacles start with are in the mesh
		dtCrowd* m_Crowd = nullptr;
		std::unordered_map<entt::entity, std::unique_ptr<Agent>> m_Agents;
		std::unordered_map<entt::entity, std::unique_ptr<Obstacle>> m_Obstacles;
		std::vector<Entity> m_LinkEntities;
		bool m_Running = false, m_FirstUpdate = true;
		static inline std::string s_Name = "NavigationSystem";
	};

}
