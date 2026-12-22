#include "stpch.h"
#include "ScriptBindings.h"
#include "Scene/Components.h"

// "Lunex.Rigs": RigComponent

namespace Lunex::ScriptBindings {

	namespace {
		RigComponent* RigOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<RigComponent>() ? &e.GetComponent<RigComponent>() : nullptr;
		}
		std::string Text(const char* s) { return s ? std::string(s) : std::string(); }
	}

	void BindRigService() {
		static RigService t{};
		t.Size = sizeof(RigService);
		t.Has = [](void* e) { return RigOf(e) != nullptr; };
		t.SetProperty = [](void* e, const char* name, const char* bone, float value) {
			if (RigComponent* r = RigOf(e); r && name) r->SetProperty(name, value, Text(bone));
		};
		t.GetProperty = [](void* e, const char* name, const char* bone) {
			RigComponent* r = RigOf(e);
			return r && name ? r->GetProperty(name, Text(bone)) : 0.0f;
		};
		t.GetBoneMatrix = [](void* e, const char* bone, float* out16) {
			RigComponent* r = RigOf(e);
			if (!r || !out16 || !r->Instance || !r->Instance->Arm) return false;
			const int i = r->Instance->Arm->Find(Text(bone));
			if (i < 0 || i >= (int)r->Instance->PoseData.Channels.size()) return false;
			const glm::mat4 m = r->Instance->WorldMatrix() * r->Instance->PoseData.Channels[i].PoseMatrix;
			const float* p = &m[0][0];
			for (int k = 0; k < 16; k++) out16[k] = p[k];
			return true;
		};
		t.SetFrameRate = [](void* e, float fps) { if (RigComponent* r = RigOf(e); r && fps > 0.0f) r->FrameRate = fps; };
		t.SetEnabled = [](void* e, bool enabled) { if (RigComponent* r = RigOf(e)) r->Enabled = enabled; };
		RegisterService("Lunex.Rigs", &t);
	}

}
