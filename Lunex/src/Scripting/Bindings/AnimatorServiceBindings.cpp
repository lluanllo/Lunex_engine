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
			return a && a->GraphRun.Instance ? a->GraphRun.Instance->StateTime(layer) : 0.0f;
		};
		t.GetMachineState = [](void* e, const char* machine, char* out, int size) {
			AnimatorComponent* a = AnimatorOf(e);
			if (!a || !a->GraphRun.Instance || !machine) return -1;
			return CopyText(a->GraphRun.Instance->CurrentStateName(std::string(machine)), out, size);
		};
		t.SetVector = [](void* e, const char* name, const float* v) {
			if (AnimatorComponent* a = AnimatorOf(e); a && name && v) a->SetVectorParameter(name, glm::vec3(v[0], v[1], v[2]));
		};
		t.PlayMontage = [](void* e, const char* clip, const char* slot, float rate, float in, float out, float start, bool loop) {
			AnimatorComponent* a = AnimatorOf(e);
			if (!a || !clip) return false;
			Anim::MontageSettings m;
			if (slot && *slot) m.Slot = slot;
			m.Rate = rate; m.BlendIn = in; m.BlendOut = out; m.Start = start; m.Loop = loop;
			return a->PlayMontage(clip, m);
		};
		t.StopMontage = [](void* e, const char* slot, float out) { if (AnimatorComponent* a = AnimatorOf(e)) a->StopMontage(slot ? slot : "", out); };
		t.IsMontagePlaying = [](void* e, const char* slot) { AnimatorComponent* a = AnimatorOf(e); return a && a->IsMontagePlaying(slot ? slot : ""); };
		t.GetCurve = [](void* e, const char* name) { AnimatorComponent* a = AnimatorOf(e); return a && name && a->GraphRun.Instance ? a->GraphRun.Instance->GetCurve(name) : 0.0f; };
		t.GetRootMotion = [](void* e, float* v, float* yaw) {
			AnimatorComponent* a = AnimatorOf(e);
			if (!a || !v) return false;
			v[0] = a->RootMotionDelta.x; v[1] = a->RootMotionDelta.y; v[2] = a->RootMotionDelta.z;
			if (yaw) *yaw = a->RootMotionYaw;
			return a->RootMotion != Anim::RootMotionMode::Off;
		};
		RegisterService("Lunex.Animators", &t);
	}

}
