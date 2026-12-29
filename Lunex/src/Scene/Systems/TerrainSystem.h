#pragma once

/**
 * @file TerrainSystem.h
 * @brief Keeps the mesh of every TerrainComponent up to date with its heights (only the chunks
 * that changed are rebuilt) and shows it through the entity's MeshComponent. When a Geometry
 * Nodes component shows its result there instead (MeshComponent::Generated), a new terrain mesh
 * is handed to it as its new input.
 *
 * While the game runs the ground can be asked and changed (scripts, blueprints, explosions): the collider follows it
 * (PhysicsSystem3D, TerrainShape), and so do the snow over it and the other machines of a multiplayer game.
 */

#include "Scene/Core/ISceneSystem.h"

#include <entt.hpp>
#include <glm/glm.hpp>

#include <string>

namespace Lunex {

	class Scene;

	class TerrainSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnUpdate(Timestep ts, SceneMode mode) override;

		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Terrain; }

		struct Place {
			entt::entity Of = entt::null;
			glm::vec3 Surface{ 0.0f }, Normal{ 0.0f, 1.0f, 0.0f };
		};
		// The terrain under or over a point, the nearest if there are several. False: there is none
		static bool Find(Scene& scene, const glm::vec3& point, Place& out);
		// A hole with its rim (negative: a mound), in metres. False: no terrain there, or another machine decides about it
		static bool Dig(Scene& scene, const glm::vec3& point, float radius, float depth);
		static bool Smooth(Scene& scene, const glm::vec3& point, float radius, float strength);
		// Flat, at the height of the point
		static bool Level(Scene& scene, const glm::vec3& point, float radius);
		// An explosion: a crater in the terrains that have them
		static void Blast(Scene& scene, const glm::vec3& center, float radius);

	private:
		SceneContext* m_Context = nullptr;
		static inline std::string s_Name = "TerrainSystem";
	};

}
