#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Renderer/Style/StyleControl.h"

// "Lunex.Style": the Render Style of an entity, or that of the scene when it has none

namespace Lunex::ScriptBindings {

	namespace {
		RenderStyleComponent* StyleOf(void* handle) { return CurrentScene() ? StyleControl::Find(*CurrentScene(), EntityOf(handle)) : nullptr; }
		std::string Text(const char* text) { return text ? text : ""; }
	}

	void BindStyleService() {
		static StyleService t{};
		t.Size = sizeof(StyleService);
		t.Has = [](void* e) { return StyleOf(e) != nullptr; };
		t.SetEnabled = [](void* e, bool on) { if (auto* style = StyleOf(e)) style->Enabled = on; };
		t.SetLighting = [](void* e, const char* shader) {
			if (!CurrentScene()) return false;
			const bool done = StyleControl::SetLighting(StyleControl::FindOrMake(*CurrentScene(), EntityOf(e)), Text(shader));
			if (!done) Warn("style.SetLighting", e, "it is not a lighting shader that works");
			return done;
		};
		t.Enable = [](void* e, const char* shader, bool on) {
			if (!CurrentScene()) return false;
			if (!on && !StyleOf(e)) return true;
			const bool done = StyleControl::Enable(StyleControl::FindOrMake(*CurrentScene(), EntityOf(e)), Text(shader), on);
			if (!done) Warn("style.Enable", e, "it is not in its Render Style, nor the path of an effect shader that works");
			return done;
		};
		t.IsEnabled = [](void* e, const char* shader) {
			auto* style = StyleOf(e);
			const ShaderUse* use = style ? StyleControl::Use(*style, Text(shader)) : nullptr;
			return use && style->Enabled && use->Enabled && !use->Shader.empty();
		};
		t.SetValue = [](void* e, const char* shader, const char* name, const float* value) {
			auto* style = StyleOf(e);
			const bool done = style && value && StyleControl::SetValue(*style, Text(shader), Text(name), { value[0], value[1], value[2], value[3] });
			if (!done) Warn("style.Set", e, "no shader of its Render Style has that value");
			return done;
		};
		t.GetValue = [](void* e, const char* shader, const char* name, float* value) {
			auto* style = StyleOf(e);
			const glm::vec4 v = style ? StyleControl::GetValue(*style, Text(shader), Text(name)) : glm::vec4(0.0f);
			for (int i = 0; i < 4 && value; i++) value[i] = v[i];
		};
		t.SetImage = [](void* e, const char* shader, const char* name, const char* path) {
			auto* style = StyleOf(e);
			const bool done = style && StyleControl::SetImage(*style, Text(shader), Text(name), Text(path));
			if (!done) Warn("style.SetImage", e, "no shader of its Render Style has that image");
			return done;
		};
		RegisterService("Lunex.Style", &t);
	}

}
