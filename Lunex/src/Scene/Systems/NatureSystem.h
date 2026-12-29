#pragma once

/**
 * @file NatureSystem.h
 * @brief Shows the .lunature of every NatureComponent through the entity's MeshComponent. They grow on workers, all at once;
 * the first ones of a scene are waited for, what is planted later appears when it is ready. It also gives them the air that
 * moves them: a breeze, and what the force fields do.
 */

#include "Scene/Core/ISceneSystem.h"

#include <entt.hpp>
#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class NatureSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override;
		void OnDetach() override;
		PreloadStep OnPreload() override;
		void OnRuntimePrepare(SceneMode mode) override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Geometry; }

	private:
		// True while something is still growing
		bool Show(bool wait);
		void OnRemoved(entt::registry& registry, entt::entity e);
		void Blow(float dt);

		SceneContext* m_Context = nullptr;
		bool m_First = true;
		// One matrix each, that the renderers read (MeshComponent::Wind): what no field reaches shares one
		using Air = std::vector<glm::mat4>;
		std::shared_ptr<Air> m_Breeze;
		std::unordered_map<entt::entity, std::shared_ptr<Air>> m_Airs;
		double m_Time = 0.0;
		static inline std::string s_Name = "NatureSystem";
	};

}
