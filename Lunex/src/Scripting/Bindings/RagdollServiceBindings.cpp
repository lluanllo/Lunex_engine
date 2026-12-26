#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/RagdollSystem.h"

// "Lunex.Ragdolls": RagdollComponent

namespace Lunex::ScriptBindings {

	namespace {
		RagdollComponent* RagdollOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<RagdollComponent>() ? &e.GetComponent<RagdollComponent>() : nullptr;
		}
		RagdollComponent* RagdollFor(void* handle, const char* function) {
			return ComponentFor<RagdollComponent>(handle, function, "has no Ragdoll component");
		}
	}

	void BindRagdollService() {
		static RagdollService t{};
		t.Size = sizeof(RagdollService);
		t.Has = [](void* e) { return RagdollOf(e) != nullptr; };
		t.IsActive = [](void* e) { RagdollComponent* r = RagdollOf(e); return r && r->Active; };
		t.SetActive = [](void* e, bool active) { if (RagdollComponent* r = RagdollFor(e, "ragdoll.SetActive")) r->Active = active; };
		t.Push = [](void* e, const float* point, const float* impulse) {
			RagdollComponent* r = RagdollFor(e, "ragdoll.Push");
			return r && point && impulse &&
				RagdollSystem::Push(*r, glm::vec3(point[0], point[1], point[2]), glm::vec3(impulse[0], impulse[1], impulse[2]));
		};
		t.GetRootPosition = [](void* e, float* xyz) {
			RagdollComponent* r = RagdollOf(e);
			glm::vec3 p;
			if (!r || !xyz || !RagdollSystem::RootPosition(*r, p)) return false;
			for (int i = 0; i < 3; i++) xyz[i] = p[i];
			return true;
		};
		RegisterService("Lunex.Ragdolls", &t);
	}

}
