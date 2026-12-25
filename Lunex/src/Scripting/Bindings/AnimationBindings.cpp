#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/AnimatorClips.h"
#include "Resources/Mesh/Model.h"

// Skeletal animation (AnimatorComponent)

namespace Lunex::ScriptBindings {

	void BindAnimation(EngineContext& context) {
		context.PlayAnimation = [](void* entity, int clipIndex) {
			auto* animator = ComponentFor<AnimatorComponent>(entity, "PlayAnimation", "has no Animator component");
			if (!animator) return;
			animator->Play(clipIndex);
			// A clip that is not there: the animation system plays the last one instead
			Entity ent = EntityOf(entity);
			if (clipIndex < 0 || !ent.HasComponent<MeshComponent>()) return;
			const auto& mesh = ent.GetComponent<MeshComponent>();
			if (mesh.MeshModel && clipIndex >= AnimatorClips::Count(*mesh.MeshModel, *animator))
				Warn("PlayAnimation", entity, "has no clip number", std::to_string(clipIndex).c_str());
		};

		context.StopAnimation = [](void* entity) {
			if (auto* animator = ComponentToStop<AnimatorComponent>(entity, "StopAnimation", "has no Animator component")) animator->Stop();
		};

	}

}
