#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Components.h"

#include <cstring>

// "Lunex.ShapeKeys": ShapeKeysComponent

namespace Lunex::ScriptBindings {

	namespace {
		ShapeKeysComponent* ShapesOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<ShapeKeysComponent>() ? &e.GetComponent<ShapeKeysComponent>() : nullptr;
		}
		ShapeKeysComponent* ShapesFor(void* handle, const char* function) {
			return ComponentFor<ShapeKeysComponent>(handle, function, "has no Shape Keys component");
		}
	}

	void BindShapeKeyService() {
		static ShapeKeyService t{};
		t.Size = sizeof(ShapeKeyService);
		t.Has = [](void* e) { return ShapesOf(e) != nullptr; };
		t.Set = [](void* e, const char* key, float value) {
			ShapeKeysComponent* s = ShapesFor(e, "shapes.Set");
			if (!s || !key) return false;
			if (s->SetValue(key, value)) return true;
			Warn("shapes.Set", e, "has no shape key", key);
			return false;
		};
		t.Get = [](void* e, const char* key) {
			ShapeKeysComponent* s = ShapesOf(e);
			return s && key ? s->GetValue(key) : 0.0f;
		};
		t.Count = [](void* e) { ShapeKeysComponent* s = ShapesOf(e); return s ? static_cast<int>(s->Keys.size()) : 0; };
		t.GetName = [](void* e, int index, char* out, int outSize) {
			ShapeKeysComponent* s = ShapesOf(e);
			if (!s || index < 0 || index >= static_cast<int>(s->Keys.size()) || !out || outSize <= 0) return 0;
			const std::string& name = s->Keys[static_cast<size_t>(index)].Name;
			const int n = std::min(static_cast<int>(name.size()), outSize - 1);
			std::memcpy(out, name.data(), static_cast<size_t>(n));
			out[n] = 0;
			return n;
		};
		t.SetMute = [](void* e, const char* key, bool mute) {
			if (ShapeKeysComponent* s = ShapesFor(e, "shapes.SetMute"); s && key) {
				const int i = s->Find(key);
				if (i >= 0) s->Keys[static_cast<size_t>(i)].Mute = mute;
				else Warn("shapes.SetMute", e, "has no shape key", key);
			}
		};
		RegisterService("Lunex.ShapeKeys", &t);
	}

}
