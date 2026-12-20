#pragma once

#include "Core/Core.h"
#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"

#include <set>

namespace Lunex {

	namespace AI { class BehaviorRun; }

	/**
	 * @class BehaviorSystem
	 * @brief Runs the behavior trees (BehaviorTreeComponent) in Play mode, just before the scripts.
	 */
	class BehaviorSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Script) - 3); }

		// The tree that runs on an entity; null when there is none
		static AI::BehaviorRun* Of(Entity entity);

	private:
		// Makes the run of an entity when it has none, or when its tree is another one
		void Prepare(entt::entity entity);

		bool m_Running = false;
		std::set<std::string> m_Missing;   // trees already said to be missing
		static inline std::string s_Name = "BehaviorSystem";
	};

}
