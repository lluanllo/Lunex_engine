#pragma once

/**
 * @file NatureSystem.h
 * @brief Shows the .lunature of every NatureComponent through the entity's MeshComponent. They grow on workers, all at once;
 * the first ones of a scene are waited for, what is planted later appears when it is ready.
 */

#include "Scene/Core/ISceneSystem.h"

#include <entt.hpp>

#include <string>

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

		SceneContext* m_Context = nullptr;
		bool m_First = true;
		static inline std::string s_Name = "NatureSystem";
	};

}
