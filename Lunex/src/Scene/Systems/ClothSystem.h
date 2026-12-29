#pragma once

/**
 * @file ClothSystem.h
 * @brief Cloth simulation (XPBD with small substeps)
 *
 * Every ClothComponent owns a particle mesh simulated in world space: stretch and bending
 * constraints, wind, pins, collision against the Bullet world (dynamic bodies are pushed back),
 * optional self collision and tearing. The result is written to a private copy of the mesh, so
 * the source asset is never modified.
 */

#include "Scene/Core/ISceneSystem.h"

#include <entt.hpp>
#include <glm/glm.hpp>

#include <memory>
#include <vector>

namespace Lunex {

	struct ClothComponent;
	class Model;
	class Mesh;

	// Simulation state of one cloth
	struct ClothRuntime {
		struct Particle {
			glm::vec3 Position{ 0.0f }, Previous{ 0.0f }, Velocity{ 0.0f };
			float InvMass = 1.0f;
			glm::vec3 PinLocal{ 0.0f };   // pinned particles: position in the space of the pin target
			float Hold = 0.0f;            // of a pin group, below 1: how strongly it is drawn to PinLocal
		};
		struct Edge { uint32_t A = 0, B = 0; float Rest = 0.0f; bool Broken = false; };

		std::vector<Particle> Particles;
		std::vector<Edge> Stretch, Bend;
		std::vector<uint32_t> Triangles;                    // particle indices
		std::vector<bool> TriangleAlive;
		std::vector<std::vector<uint32_t>> EdgeTriangles;   // per stretch edge
		std::vector<uint32_t> VertexParticle;               // render vertex -> particle
		Ref<Model> Render;                                  // private copy shown instead of the source mesh
		Ref<Model> Source;
		float Time = 0.0f;
		float Owed = 0.0f;                                  // seconds since its last step (FramesPerStep)
		float Reach = 0.0f;                                 // radius, as it was made
		uint32_t TornEdges = 0;
		bool IndicesDirty = false;

		// What a hand holds of it (ClothSystem::Hold): like pinned ones, to a point of the world
		struct Held { uint32_t Particle = 0; glm::vec3 Offset{ 0.0f }; float InvMass = 1.0f; glm::vec3 Pin{ 0.0f }; };
		std::vector<Held> Hand;
		glm::vec3 HandAt{ 0.0f }, HandGoal{ 0.0f };
	};

	class ForceFields;

	class ClothSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override;
		void OnDetach() override;
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;
		void OnSceneEvent(const SceneSystemEvent&) override {}

		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Animation; }   // after physics
		// Edit mode: only shows the generated grid
		bool IsActiveInMode(SceneMode mode) const override { return IsPhysicsActiveInMode(mode) || mode == SceneMode::Edit; }

		// Grid mesh used when the cloth does not simulate the entity's own mesh
		static Ref<Model> CreateGrid(const ClothComponent& cloth);

		// ---- While it runs ----

		// A ray (`direction` of length 1) and its triangles. `distance`: how far to look; then, where it is
		static bool Meets(const ClothComponent& cloth, const glm::vec3& from, const glm::vec3& direction, float& distance, glm::vec3& normal);
		// Takes a handful of it by a point, until it is let go. False: nothing there is loose
		static bool Hold(ClothComponent& cloth, const glm::vec3& point);
		// Where the hand goes, and where it is. False: it does not hold it any more
		static bool MoveHeld(ClothComponent& cloth, const glm::vec3& point, glm::vec3& at);
		static void LetGo(ClothComponent& cloth);
		// Impulse (N s) shared by what is within `radius` of a point
		static void Push(ClothComponent& cloth, const glm::vec3& point, const glm::vec3& impulse, float radius);

	private:
		void Build(entt::entity e, ClothComponent& cloth);
		struct Work;
		void Prepare(Work& work, const ForceFields& fields, float dt);             // what it needs from the scene and the physics world
		static void Step(Work& work, float dt);        // any thread
		void UpdateMesh(entt::entity e, ClothComponent& cloth);

		static inline std::string s_Name = "ClothSystem";
		SceneContext* m_Context = nullptr;
		uint32_t m_Frame = 0;
	};

}
