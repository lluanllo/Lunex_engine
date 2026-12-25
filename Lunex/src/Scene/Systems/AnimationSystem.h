#pragma once

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Core/Core.h"
#include "Scene/Entity.h"
#include "Resources/Animation/Animation.h"
#include <vector>

namespace Lunex {

	struct RigComponent;

	/**
	 * @class AnimationSystem
	 * @brief Advances AnimatorComponents and computes their skinning palettes.
	 *
	 * Runs after scripts and physics so gameplay can change the clip/speed in the
	 * same frame. In Edit mode only animators with PreviewInEditor advance; the
	 * rest show the pose at their current time (bind pose at t = 0).
	 */
	class AnimationSystem : public ISceneSystem {
	public:
		AnimationSystem() = default;
		~AnimationSystem() override = default;

		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		// The clips and graphs of the animators, and the models that are written into, one a step
		PreloadStep OnPreload() override;
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Animation; }

	private:
		void UpdateShapeKeys();
		void EvaluateRig(Entity owner, RigComponent& rig, const Skeleton& skeleton, std::vector<NodeTRS>& pose, float time);

		uint32_t m_Frame = 0;
		std::vector<std::pair<entt::entity, int>> m_ToPreload;   // an entity, one of its clips (or something else)
		bool m_Preloading = false;
		static inline std::string s_Name = "AnimationSystem";
	};

} // namespace Lunex
