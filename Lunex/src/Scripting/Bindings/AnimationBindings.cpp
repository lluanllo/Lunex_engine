#include "stpch.h"
#include "ScriptBindings.h"

// Skeletal animation (AnimatorComponent)

namespace Lunex::ScriptBindings {

	void BindAnimation(EngineContext& context) {
		context.PlayAnimation = [](void* entity, int clipIndex) {
			Entity ent = EntityOf(entity);
			if (!ent) return;
			if (ent.HasComponent<AnimatorComponent>()) ent.GetComponent<AnimatorComponent>().Play(clipIndex);
		};

		context.StopAnimation = [](void* entity) {
			Entity ent = EntityOf(entity);
			if (!ent) return;
			if (ent.HasComponent<AnimatorComponent>()) ent.GetComponent<AnimatorComponent>().Stop();
		};

	}

}
