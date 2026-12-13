#include "stpch.h"
#include "ScriptBindings.h"

// "Lunex.Text" (TextComponent) and "Lunex.Sprites" (SpriteRendererComponent)

namespace Lunex::ScriptBindings {

	namespace {
		template<typename Component>
		Component* ComponentOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<Component>() ? &e.GetComponent<Component>() : nullptr;
		}
		void ToFloats(const glm::vec4& c, float* out) { for (int i = 0; i < 4; i++) out[i] = c[i]; }
		glm::vec4 FromFloats(const float* c) { return glm::vec4(c[0], c[1], c[2], c[3]); }
	}

	void BindTextService() {
		static TextService t{};
		t.Size = sizeof(TextService);
		t.Has = [](void* e) { return ComponentOf<TextComponent>(e) != nullptr; };
		t.GetText = [](void* e, char* out, int size) { auto* c = ComponentOf<TextComponent>(e); return CopyText(c ? c->Text : std::string(), out, size); };
		t.SetText = [](void* e, const char* utf8) { if (auto* c = ComponentOf<TextComponent>(e); c && utf8) c->Text = utf8; };
		t.GetColor = [](void* e, float* rgba) { auto* c = ComponentOf<TextComponent>(e); ToFloats(c ? c->Color : glm::vec4(1.0f), rgba); };
		t.SetColor = [](void* e, const float* rgba) { if (auto* c = ComponentOf<TextComponent>(e); c && rgba) c->Color = FromFloats(rgba); };
		t.GetSize = [](void* e) { auto* c = ComponentOf<TextComponent>(e); return c ? c->Size : 0.0f; };
		t.SetSize = [](void* e, float size) { if (auto* c = ComponentOf<TextComponent>(e); c && size > 0.0f) c->Size = size; };
		RegisterService("Lunex.Text", &t);
	}

	void BindSpriteService() {
		static SpriteService t{};
		t.Size = sizeof(SpriteService);
		t.Has = [](void* e) { return ComponentOf<SpriteRendererComponent>(e) != nullptr; };
		t.GetColor = [](void* e, float* rgba) { auto* c = ComponentOf<SpriteRendererComponent>(e); ToFloats(c ? c->Color : glm::vec4(1.0f), rgba); };
		t.SetColor = [](void* e, const float* rgba) { if (auto* c = ComponentOf<SpriteRendererComponent>(e); c && rgba) c->Color = FromFloats(rgba); };
		t.GetTiling = [](void* e) { auto* c = ComponentOf<SpriteRendererComponent>(e); return c ? c->TilingFactor : 1.0f; };
		t.SetTiling = [](void* e, float tiling) { if (auto* c = ComponentOf<SpriteRendererComponent>(e)) c->TilingFactor = tiling; };
		RegisterService("Lunex.Sprites", &t);
	}

}
