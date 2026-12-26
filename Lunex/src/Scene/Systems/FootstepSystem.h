#pragma once

/**
 * @file FootstepSystem.h
 * @brief Plays the Footsteps components: notices each step (events of the animation, feet of the skeleton or
 * distance walked) and what is under it, and plays the clip of that surface.
 */

#include "Scene/Core/ISceneSystem.h"

#include <glm/glm.hpp>

#include <string>

namespace Lunex {

	class Entity;
	struct FootstepsComponent;

	class FootstepSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnUpdate(Timestep ts, SceneMode mode) override;
		void OnSceneEvent(const SceneSystemEvent&) override {}

		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play || mode == SceneMode::Simulate; }
		const std::string& GetName() const override { return s_Name; }
		// After the animation and what moves entities, before the sounds
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(460); }

		// What an entity is made of: the surface of its material, else of the mesh's own materials. Empty: not said
		static std::string SurfaceOf(Entity entity);
		// The same where something hit it: the material of that triangle of its mesh collider (-1: not known). A collider
		// without a mesh of its own is made of what its parents are
		static std::string SurfaceAt(Entity entity, int triangle);

	private:
		void Update(Entity entity, FootstepsComponent& steps, float dt);
		void Step(Entity entity, FootstepsComponent& steps, const glm::vec3& at, float loudness);

		SceneContext* m_Context = nullptr;
		static inline std::string s_Name = "FootstepSystem";
	};

}
