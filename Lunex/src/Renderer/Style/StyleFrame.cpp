#include "stpch.h"
#include "StyleFrame.h"

#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Renderer/Style/ShaderFiles.h"
#include "Renderer/Texture.h"
#include "Renderer/Textures/TextureLibrary.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <algorithm>

namespace Lunex {

	namespace {
		// Textures in use, asked for by path every frame
		Ref<Texture2D> TextureOf(const std::string& path, bool color) {
			struct Held { Ref<Texture2D> Texture; uint64_t Asked = 0; };
			static auto& s_Held = *new std::unordered_map<std::string, Held>();   // (leaked: it holds GPU objects)
			static uint64_t s_Count = 0;
			if (path.empty()) return nullptr;
			if ((++s_Count & 4095) == 0) std::erase_if(s_Held, [](const auto& h) { return h.second.Asked + 4096 < s_Count; });
			Held& h = s_Held[(color ? "c" : "d") + path];
			if (!h.Texture) h.Texture = TextureLibrary::Load(path, color);
			h.Asked = s_Count;
			return h.Texture && h.Texture->IsLoaded() ? h.Texture : nullptr;
		}
	}

	void StyleStage::Look(const StyleView& v) {
		const glm::mat4 inverse = glm::inverse(v.ViewProjection);
		Values[0] = glm::vec4(MaterialGraph::GraphTime(), v.Size, v.PixelScale);
		for (int c = 0; c < 4; c++) {
			Values[1 + c] = inverse[c];
			Values[5 + c] = v.ViewProjection[c];
			Values[10 + c] = v.View[c];
		}
		Values[9] = glm::vec4(v.Camera, 1.0f);
		Values[14] = glm::vec4(v.Normals ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
	}

	bool StyleFrame::Has(bool hdr) const {
		return std::any_of(Effects.begin(), Effects.end(), [&](const StyleStage& e) { return e.Code->Hdr == hdr; });
	}

	void StyleFrame::Look(const StyleView& view) {
		if (Lighting.Code) Lighting.Look(view);
		for (StyleStage& e : Effects) e.Look(view);
	}

	StyleStage StageOf(const ShaderUse& use, ShaderKind kind) {
		StyleStage out;
		if (!use.Enabled) return out;
		const Ref<ShaderFile> file = ShaderFiles::Get(use.Shader);
		if (!file || !file->Good() || file->Good()->Kind != kind) return out;
		out.Code = file->Good();
		for (const ShaderValue& v : out.Code->Values) {
			if (v.Kind == ShaderValue::Type::Texture) {
				const auto it = use.Textures.find(v.Name);
				if (it != use.Textures.end()) out.Textures[v.Slot] = TextureOf(it->second, v.Color);
				continue;
			}
			const auto it = use.Values.find(v.Name);
			out.Values[ShaderCode::kFirstValue + v.Slot] = it != use.Values.end() ? it->second : v.Default;
		}
		return out;
	}

	StyleFrame StyleOf(Scene& scene) {
		StyleFrame out;
		const auto view = scene.GetAllEntitiesWith<RenderStyleComponent>();
		if (view.empty()) return out;
		ShaderFiles::Update();
		for (const auto e : view) {
			const auto& style = view.get<RenderStyleComponent>(e);
			if (!style.Enabled || scene.IsHidden(e)) continue;
			out.Lighting = StageOf(style.Lighting, ShaderKind::Lighting);
			for (const ShaderUse& use : style.Effects) {
				if (out.Effects.size() == StyleFrame::kMaxEffects) break;
				if (StyleStage stage = StageOf(use, ShaderKind::Post); stage.Code) out.Effects.push_back(std::move(stage));
			}
			break;
		}
		return out;
	}

}
