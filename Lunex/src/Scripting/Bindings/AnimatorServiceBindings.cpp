#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Components.h"
#include "Scene/Systems/BoneAttachmentSystem.h"

// "Lunex.Animators": AnimatorComponent and its animation graph

namespace Lunex::ScriptBindings {

	namespace {
		AnimatorComponent* AnimatorOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<AnimatorComponent>() ? &e.GetComponent<AnimatorComponent>() : nullptr;
		}
		constexpr const char* kNoAnimator = "has no Animator component";
		constexpr const char* kNoGraph = "has an Animator without an animation graph";
		constexpr const char* kNoParameter = "has no animation graph parameter";
		constexpr const char* kParameterCall = "animator.SetFloat/SetInt/SetBool/SetTrigger";

		AnimatorComponent* AnimatorFor(void* handle, const char* function) {
			return ComponentFor<AnimatorComponent>(handle, function, kNoAnimator);
		}
		// An Animator that is going to play a montage (which a graph plays)
		AnimatorComponent* MontageFor(void* handle, const char* function) {
			AnimatorComponent* a = AnimatorFor(handle, function);
			if (a && !a->GraphRun.Instance && a->Graph.empty()) Warn(function, handle, kNoGraph);
			return a;
		}
	}

	void BindAnimatorService() {
		static AnimatorService t{};
		t.Size = sizeof(AnimatorService);
		t.Has = [](void* e) { return AnimatorOf(e) != nullptr; };
		t.SetParameter = [](void* e, const char* name, float value) {
			AnimatorComponent* a = AnimatorFor(e, kParameterCall);
			if (!a || !name) return;
			if (a->GraphRun.Instance && a->GraphRun.Instance->SetFloat(name, value)) return;
			a->SetParameter(name, value);   // kept for when the graph runs
			if (a->GraphRun.Instance) Warn(kParameterCall, e, kNoParameter, name);
			else if (a->Graph.empty()) Warn(kParameterCall, e, kNoGraph);
		};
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
			AnimatorComponent* a = AnimatorFor(e, "animator.SetVector");
			if (!a || !name || !v) return;
			const glm::vec3 value(v[0], v[1], v[2]);
			if (a->GraphRun.Instance && a->GraphRun.Instance->SetVector(name, value)) return;
			a->SetVectorParameter(name, value);
			if (a->GraphRun.Instance) Warn("animator.SetVector", e, kNoParameter, name);
			else if (a->Graph.empty()) Warn("animator.SetVector", e, kNoGraph);
		};
		t.PlayMontage = [](void* e, const char* clip, const char* slot, float rate, float in, float out, float start, bool loop) {
			AnimatorComponent* a = MontageFor(e, "animator.PlayMontage");
			if (!a || !clip) return false;
			Anim::MontageSettings m;
			if (slot && *slot) m.Slot = slot;
			m.Rate = rate; m.BlendIn = in; m.BlendOut = out; m.Start = start; m.Loop = loop;
			return a->PlayMontage(clip, m);
		};
		t.StopMontage = [](void* e, const char* slot, float out) {
			if (auto* a = ComponentToStop<AnimatorComponent>(e, "animator.StopMontage", kNoAnimator)) a->StopMontage(slot ? slot : "", out);
		};
		t.IsMontagePlaying = [](void* e, const char* slot) { AnimatorComponent* a = AnimatorOf(e); return a && a->IsMontagePlaying(slot ? slot : ""); };
		t.GetCurve = [](void* e, const char* name) { AnimatorComponent* a = AnimatorOf(e); return a && name && a->GraphRun.Instance ? a->GraphRun.Instance->GetCurve(name) : 0.0f; };
		t.GetRootMotion = [](void* e, float* v, float* yaw) {
			AnimatorComponent* a = AnimatorOf(e);
			if (!a || !v) return false;
			v[0] = a->RootMotionDelta.x; v[1] = a->RootMotionDelta.y; v[2] = a->RootMotionDelta.z;
			if (yaw) *yaw = a->RootMotionYaw;
			return a->RootMotion != Anim::RootMotionMode::Off;
		};
		t.GetBoneMatrix = [](void* e, const char* bone, float* out16) {
			AnimatorComponent* a = AnimatorOf(e);
			if (!a || !bone || !out16) return false;
			Entity entity = EntityOf(e);
			if (!entity.HasComponent<MeshComponent>()) return false;
			const auto& mesh = entity.GetComponent<MeshComponent>();
			if (!mesh.MeshModel || !mesh.MeshModel->GetSkeleton()) return false;
			const Skeleton& skel = *mesh.MeshModel->GetSkeleton();
			const auto it = skel.NodeIndexByName.find(bone);
			if (it == skel.NodeIndexByName.end() || it->second >= int(a->NodeTransforms.size())) return false;
			const glm::mat4 m = entity.GetScene()->GetWorldTransform(entity) * a->NodeTransforms[it->second];
			const float* p = &m[0][0];
			for (int k = 0; k < 16; k++) out16[k] = p[k];
			return true;
		};
		t.PlayMontageSections = [](void* e, const char* clip, const char* sections, const char* start, const char* slot, float rate, float in, float out) {
			AnimatorComponent* a = MontageFor(e, "animator.PlayMontageSections");
			if (!a || !clip) return false;
			Anim::MontageSettings m;
			if (slot && *slot) m.Slot = slot;
			m.Rate = rate; m.BlendIn = in; m.BlendOut = out;
			m.Sections = sections ? sections : "";
			m.StartSection = start ? start : "";
			return a->PlayMontage(clip, m);
		};
		t.JumpToSection = [](void* e, const char* section, const char* slot) {
			AnimatorComponent* a = AnimatorFor(e, "animator.JumpToSection");
			if (!a || !section) return false;
			if (a->JumpToSection(section, slot ? slot : "")) return true;
			// With nothing playing in the slot there is nothing to jump in
			if (a->IsMontagePlaying(slot ? slot : "")) Warn("animator.JumpToSection", e, "is playing no montage with a section", section);
			return false;
		};
		t.SetNextSection = [](void* e, const char* section, const char* next, const char* slot) {
			AnimatorComponent* a = AnimatorFor(e, "animator.SetNextSection");
			if (!a || !section) return false;
			if (a->SetNextSection(section, next ? next : "", slot ? slot : "")) return true;
			if (a->IsMontagePlaying(slot ? slot : "")) Warn("animator.SetNextSection", e, "is playing no montage with those sections, from", section);
			return false;
		};
		t.GetSection = [](void* e, const char* slot, char* out, int size) {
			AnimatorComponent* a = AnimatorOf(e);
			return a ? CopyText(a->CurrentSection(slot ? slot : ""), out, size) : -1;
		};
		t.Attach = [](void* what, void* e, const char* bone, const float* offset, const float* rotation) {
			Entity target = EntityFor(e, "animator.Attach"), entity = EntityFor(what, "animator.Attach");
			if (!target || !entity || !bone) return false;
			glm::mat4 at;
			if (target == entity || !BoneAttachmentSystem::BoneInWorld(target, bone, at)) { Warn("animator.Attach", e, "has no bone", bone); return false; }
			auto& c = entity.AddOrReplaceComponent<BoneAttachmentComponent>();
			c.Target = target.GetUUID();
			c.Bone = bone;
			if (offset) c.Offset = glm::vec3(offset[0], offset[1], offset[2]);
			if (rotation) c.Rotation = glm::vec3(rotation[0], rotation[1], rotation[2]);
			if (!offset && !rotation) BoneAttachmentSystem::KeepPlace(entity);
			return true;
		};
		t.Release = [](void* what) {
			Entity entity = EntityOf(what);
			if (entity && entity.HasComponent<BoneAttachmentComponent>()) entity.RemoveComponent<BoneAttachmentComponent>();
		};
		t.HideBone = [](void* e, const char* bone, bool hide) {
			AnimatorComponent* a = AnimatorFor(e, "animator.HideBone");
			if (!a || !bone) return false;
			Entity entity = EntityOf(e);
			const auto* mesh = entity.HasComponent<MeshComponent>() ? &entity.GetComponent<MeshComponent>() : nullptr;
			const Skeleton* skeleton = mesh && mesh->MeshModel ? mesh->MeshModel->GetSkeleton().get() : nullptr;
			if (!skeleton || !skeleton->NodeIndexByName.count(bone)) { Warn("animator.HideBone", e, "has no bone", bone); return false; }
			a->HideBone(bone, hide);
			return true;
		};
		t.ShowAllBones = [](void* e) { if (AnimatorComponent* a = AnimatorOf(e)) a->HiddenBones.clear(); };
		t.SetSpeed = [](void* e, float speed) { if (AnimatorComponent* a = AnimatorFor(e, "animator.SetSpeed")) a->Speed = speed; };
		t.GetSpeed = [](void* e) { const AnimatorComponent* a = AnimatorOf(e); return a ? a->Speed : 0.0f; };
		RegisterService("Lunex.Animators", &t);
	}

}
