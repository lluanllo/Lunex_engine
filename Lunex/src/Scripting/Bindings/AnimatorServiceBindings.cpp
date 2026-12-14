#include "stpch.h"
#include "ScriptBindings.h"
#include "Scene/Components.h"

// "Lunex.Animators": AnimatorComponent and its animation graph

namespace Lunex::ScriptBindings {

	namespace {
		AnimatorComponent* AnimatorOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<AnimatorComponent>() ? &e.GetComponent<AnimatorComponent>() : nullptr;
		}
	}

	void BindAnimatorService() {
		static AnimatorService t{};
		t.Size = sizeof(AnimatorService);
		t.Has = [](void* e) { return AnimatorOf(e) != nullptr; };
		t.SetParameter = [](void* e, const char* name, float value) { if (AnimatorComponent* a = AnimatorOf(e); a && name) a->SetParameter(name, value); };
		t.GetParameter = [](void* e, const char* name) { AnimatorComponent* a = AnimatorOf(e); return a && name ? a->GetParameter(name) : 0.0f; };
		t.GetState = [](void* e, int layer, char* out, int size) {
			AnimatorComponent* a = AnimatorOf(e);
			if (!a || !a->GraphRun.Instance) return -1;
			return CopyText(a->GraphRun.Instance->CurrentStateName(layer), out, size);
		};
		t.InTransition = [](void* e, int layer) { AnimatorComponent* a = AnimatorOf(e); return a && a->GraphRun.Instance && a->GraphRun.Instance->InTransition(layer); };
		t.HasEvent = [](void* e, const char* name) { AnimatorComponent* a = AnimatorOf(e); return a && name && a->HasEvent(name); };
		t.GetStateTime = [](void* e, int layer) {
			AnimatorComponent* a = AnimatorOf(e);
			if (!a || !a->GraphRun.Instance || layer < 0 || layer >= int(a->GraphRun.Instance->Layers().size())) return 0.0f;
			return a->GraphRun.Instance->Layers()[layer].Seconds;
		};
		RegisterService("Lunex.Animators", &t);
	}

}
