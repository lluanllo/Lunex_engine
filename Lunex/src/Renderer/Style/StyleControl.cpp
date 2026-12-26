#include "stpch.h"
#include "StyleControl.h"

#include "Renderer/Style/ShaderFiles.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <filesystem>

namespace Lunex::StyleControl {

	namespace {
		bool Named(const ShaderUse& use, const std::string& shader) {
			return !use.Shader.empty() && (use.Shader == shader || std::filesystem::path(use.Shader).stem().string() == shader);
		}

		std::shared_ptr<const ShaderCode> CodeOf(const ShaderUse& use) {
			const Ref<ShaderFile> file = ShaderFiles::Get(use.Shader);
			return file ? file->Good() : nullptr;
		}

		const ShaderValue* ValueOf(const ShaderCode* code, const std::string& name, bool texture) {
			if (!code) return nullptr;
			const auto it = std::find_if(code->Values.begin(), code->Values.end(), [&](const ShaderValue& v) { return v.Name == name && (v.Kind == ShaderValue::Type::Texture) == texture; });
			return it != code->Values.end() ? &*it : nullptr;
		}

		// Every one that `shader` names and has the value
		template<typename Fn>
		bool Each(RenderStyleComponent& style, const std::string& shader, const std::string& name, bool texture, Fn&& fn) {
			bool any = false;
			const auto visit = [&](ShaderUse& use) {
				if (use.Shader.empty() || (!shader.empty() && !Named(use, shader))) return;
				const auto code = CodeOf(use);
				if (const ShaderValue* value = ValueOf(code.get(), name, texture)) { fn(use, *value); any = true; }
			};
			visit(style.Lighting);
			for (ShaderUse& use : style.Effects) visit(use);
			return any;
		}
	}

	RenderStyleComponent* Find(Scene& scene, Entity of) {
		if (of && of.HasComponent<RenderStyleComponent>()) return &of.GetComponent<RenderStyleComponent>();
		const auto view = scene.GetAllEntitiesWith<RenderStyleComponent>();
		RenderStyleComponent* first = nullptr;
		for (const auto e : view) {
			auto& style = view.get<RenderStyleComponent>(e);
			if (style.Enabled && !scene.IsHidden(e)) return &style;
			if (!first) first = &style;
		}
		return first;
	}

	RenderStyleComponent& FindOrMake(Scene& scene, Entity of) {
		if (auto* found = Find(scene, of)) return *found;
		return scene.CreateEntity("Render Style").AddComponent<RenderStyleComponent>();
	}

	ShaderUse* Use(RenderStyleComponent& style, const std::string& shader) {
		if (shader.empty() || Named(style.Lighting, shader)) return &style.Lighting;
		const auto it = std::find_if(style.Effects.begin(), style.Effects.end(), [&](const ShaderUse& use) { return Named(use, shader); });
		return it != style.Effects.end() ? &*it : nullptr;
	}

	bool Enable(RenderStyleComponent& style, const std::string& shader, bool on) {
		if (ShaderUse* use = Use(style, shader)) { use->Enabled = on; return true; }
		if (!on) return true;
		const Ref<ShaderFile> file = ShaderFiles::Get(shader);
		if (!file || !file->Good() || file->Good()->Kind != ShaderKind::Post) return false;
		style.Effects.push_back({ shader });
		return true;
	}

	bool SetLighting(RenderStyleComponent& style, const std::string& shader) {
		if (!shader.empty()) {
			const Ref<ShaderFile> file = ShaderFiles::Get(shader);
			if (!file || !file->Good() || file->Good()->Kind != ShaderKind::Lighting) return false;
		}
		style.Lighting = { shader };
		return true;
	}

	bool SetValue(RenderStyleComponent& style, const std::string& shader, const std::string& name, const glm::vec4& value) {
		return Each(style, shader, name, false, [&](ShaderUse& use, const ShaderValue&) { use.Values[name] = value; });
	}

	bool SetImage(RenderStyleComponent& style, const std::string& shader, const std::string& name, const std::string& path) {
		return Each(style, shader, name, true, [&](ShaderUse& use, const ShaderValue&) { use.Textures[name] = path; });
	}

	glm::vec4 GetValue(RenderStyleComponent& style, const std::string& shader, const std::string& name) {
		glm::vec4 out(0.0f);
		bool first = true;
		Each(style, shader, name, false, [&](ShaderUse& use, const ShaderValue& value) {
			if (!std::exchange(first, false)) return;
			const auto it = use.Values.find(name);
			out = it != use.Values.end() ? it->second : value.Default;
		});
		return out;
	}

}
