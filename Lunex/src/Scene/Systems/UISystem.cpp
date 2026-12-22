#include "stpch.h"
#include "UISystem.h"

#include "Cinematics/SequenceScreen.h"
#include "Interface/UIItems.h"
#include "Interface/UIText.h"
#include "Project/Project.h"
#include "Scene/SaveGame.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace Lunex {

	namespace {
		using Element = UIElementComponent;

		std::vector<UISystem::Action> s_Actions;
		std::vector<UITween> s_Tweens;
		bool s_PointerOver = false, s_Typing = false;
		std::string s_FocusRequest;      // asked by name, given once the element is drawn
		bool s_HasFocusRequest = false;

		std::string Plain(const std::string& s) {
			std::string out;
			for (char c : s) if (std::isalnum(static_cast<unsigned char>(c))) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return out;
		}

		float* PropertyOf(Element& e, const std::string& name) {
			const std::string n = Plain(name);
			if (n == "x") return &e.Position.x;
			if (n == "y") return &e.Position.y;
			if (n == "width") return &e.Size.x;
			if (n == "height") return &e.Size.y;
			if (n == "opacity") return &e.Opacity;
			if (n == "scale") return &e.Scale;
			if (n == "rotation") return &e.Rotation;
			if (n == "offsetx") return &e.Offset.x;
			if (n == "offsety") return &e.Offset.y;
			if (n == "value") return &e.Value;
			if (n == "fontsize") return &e.FontSize;
			if (n == "scroll") return &e.ScrollTo.y;
			return nullptr;
		}

		void RunTweens(Scene& scene, float dt) {
			for (size_t i = 0; i < s_Tweens.size();) {
				Entity entity = scene.GetEntityByUUID(s_Tweens[i].Element);
				float* property = entity && entity.HasComponent<Element>() ? PropertyOf(entity.GetComponent<Element>(), s_Tweens[i].Property) : nullptr;
				float value = 0.0f;
				const bool goes = property && s_Tweens[i].Advance(dt, value);
				if (property) *property = value;
				if (goes) i++;
				else s_Tweens.erase(s_Tweens.begin() + static_cast<std::ptrdiff_t>(i));
			}
		}

		// Colors and size go to the ones of the state of the element
		void Transitions(std::vector<GameUI::Item>& items, bool running, float dt) {
			using ET = Element::ElementType;
			for (GameUI::Item& item : items) {
				Element& e = *item.E;
				glm::vec4 color = e.Color;
				float scale = 1.0f;
				const bool focus = e.Focused && GameUI::FocusState().Show;
				if (running && e.IsWidget() && item.Enabled) {
					const bool states = e.Type != ET::Slider;
					if (e.Pressed && e.Type == ET::Button) color = e.PressedColor;
					else if (states && (e.Hovered || focus || e.Editing)) color = e.HoverColor;
					scale = e.Pressed ? e.PressScale : e.Hovered || focus ? e.HoverScale : 1.0f;
				}
				if (!running || e.Transition <= 0.0f || e.StateColor.a < 0.0f) { e.StateColor = color; e.StateScale = scale; continue; }
				const float t = 1.0f - std::exp(-3.0f * dt / e.Transition);
				e.StateColor = glm::mix(e.StateColor, color, t);
				e.StateScale = std::abs(e.StateScale - scale) < 1e-3f ? scale : glm::mix(e.StateScale, scale, t);
			}
		}

		// Variables not set by the game are looked for in the values of its save slots
		bool SavedValue(const std::string& name, double& number, std::string& text) {
			if (!SaveGame::HasKey(name)) return false;
			number = SaveGame::GetNumber(name, 0.0);
			text = SaveGame::GetString(name, "");
			return true;
		}

		void LoadTranslations() {
			static double checked = -1e9;
			static std::filesystem::path folder;
			if (!Project::GetActive()) return;
			const std::filesystem::path now = Project::GetActiveAssetDirectory() / "Localization";
			const double time = ImGui::GetTime();
			if (now == folder && time - checked < 1.0) return;
			folder = now;
			checked = time;
			Localization::Load(now.string());
		}
	}

	void UISystem::Render(Scene& scene, ImDrawList* dl, const View& view) {
		if (!dl || view.Size.x < 1.0f || view.Size.y < 1.0f) return;
		LoadTranslations();
		UIData::SetFallback(SavedValue);

		// Time goes on once per frame, however many views draw the scene
		static int s_Frame = -1;
		const bool first = view.Running && s_Frame != ImGui::GetFrameCount();
		const float dt = first && !scene.IsPaused() ? std::min(ImGui::GetIO().DeltaTime, 0.1f) : 0.0f;
		if (first) { s_Frame = ImGui::GetFrameCount(); RunTweens(scene, dt); }

		std::vector<GameUI::Item> items = GameUI::Build(scene, view, dt);
		if (first) {
			if (s_HasFocusRequest) {
				auto& focus = GameUI::FocusState();
				if (s_FocusRequest.empty()) { focus = {}; s_HasFocusRequest = false; }
				for (const auto& item : items)
					if (s_HasFocusRequest && Entity{ item.Handle, &scene }.GetComponent<TagComponent>().Tag == s_FocusRequest) { focus = { item.ID, true }; s_HasFocusRequest = false; }
			}
			const GameUI::Input input = GameUI::React(scene, items, view, dt, s_Actions);
			s_PointerOver = input.OverWidget;
			s_Typing = input.Typing;
		}
		Transitions(items, view.Running, dt);
		// What cinematics show goes under the interface, that they may also take away
		const bool game = !view.Design && view.Only == 0xFFFFFFFFu;
		if (game) Cinematics::DrawScreen(dl, view.Min, view.Size);
		const float opacity = game ? Cinematics::Screen().Interface : 1.0f;
		if (opacity <= 0.001f) return;
		const int drawn = dl->VtxBuffer.Size;
		GameUI::Draw(dl, items, view);
		if (opacity < 1.0f)
			for (int i = drawn; i < dl->VtxBuffer.Size; i++) {
				ImU32& color = dl->VtxBuffer[i].col;
				const ImU32 alpha = static_cast<ImU32>(static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) * opacity);
				color = (color & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
			}
	}

	bool UISystem::GameViewProjection(Scene& scene, glm::mat4& out) {
		for (auto h : scene.GetAllEntitiesWith<TransformComponent, CameraComponent>()) {
			Entity entity{ h, &scene };
			const auto& camera = entity.GetComponent<CameraComponent>();
			if (!camera.Primary) continue;
			out = camera.Camera.GetProjection() * glm::inverse(scene.GetCameraTransform(entity));
			return true;
		}
		return false;
	}

	Entity UISystem::Pick(Scene& scene, const glm::vec2& mouse) {
		Entity best;
		int top = -1;
		for (auto h : scene.GetAllEntitiesWith<Element>()) {
			Entity entity{ h, &scene };
			const Element& e = entity.GetComponent<Element>();
			if (e.DrawIndex <= top || mouse.x < e.ClipRect.x || mouse.y < e.ClipRect.y || mouse.x >= e.ClipRect.z || mouse.y >= e.ClipRect.w) continue;
			const glm::vec3 p = glm::inverse(e.ToScreen) * glm::vec3(mouse, 1.0f);
			if (p.x < e.Rect.x || p.y < e.Rect.y || p.x > e.Rect.x + e.Rect.z || p.y > e.Rect.y + e.Rect.w) continue;
			top = e.DrawIndex;
			best = entity;
		}
		return best;
	}

	std::vector<UISystem::Action> UISystem::ConsumeActions() {
		std::vector<Action> actions;
		actions.swap(s_Actions);
		return actions;
	}

	bool UISystem::IsPointerOverUI() { return s_PointerOver; }
	bool UISystem::IsTyping() { return s_Typing; }

	Entity UISystem::FindEntity(Scene& scene, const std::string& name) {
		for (auto h : scene.GetAllEntitiesWith<Element, TagComponent>()) {
			Entity entity{ h, &scene };
			if (entity.GetComponent<TagComponent>().Tag == name) return entity;
		}
		return {};
	}

	UIElementComponent* UISystem::Find(Scene& scene, const std::string& name) {
		Entity entity = FindEntity(scene, name);
		return entity ? &entity.GetComponent<Element>() : nullptr;
	}

	// ============================================================================
	// FROM THE GAME
	// ============================================================================

	const std::vector<std::string>& UISystem::AnimatedProperties() {
		static const std::vector<std::string> names = { "X", "Y", "Width", "Height", "Opacity", "Scale", "Rotation", "Offset X", "Offset Y", "Value", "Font Size", "Scroll" };
		return names;
	}

	float* UISystem::Property(UIElementComponent& element, const std::string& name) { return PropertyOf(element, name); }

	bool UISystem::Animate(Scene& scene, const std::string& element, const std::string& property, float to, float seconds, UIEase ease, float delay, int loops, bool pingPong) {
		Entity entity = FindEntity(scene, element);
		const float* from = entity ? PropertyOf(entity.GetComponent<Element>(), property) : nullptr;
		if (!from) return false;
		StopAnimations(scene, element, property);
		UITween t;
		t.Element = static_cast<uint64_t>(entity.GetUUID());
		t.Property = property;
		t.From = *from;
		t.To = to;
		t.Duration = seconds;
		t.Delay = delay;
		t.Curve = ease;
		t.Loops = loops;
		t.PingPong = pingPong;
		s_Tweens.push_back(t);
		return true;
	}

	void UISystem::StopAnimations(Scene& scene, const std::string& element, const std::string& property) {
		Entity entity = FindEntity(scene, element);
		if (!entity) return;
		const uint64_t id = static_cast<uint64_t>(entity.GetUUID());
		std::erase_if(s_Tweens, [&](const UITween& t) { return t.Element == id && (property.empty() || Plain(t.Property) == Plain(property)); });
	}

	bool UISystem::IsAnimating(Scene& scene, const std::string& element) {
		Entity entity = FindEntity(scene, element);
		return entity && std::any_of(s_Tweens.begin(), s_Tweens.end(), [id = static_cast<uint64_t>(entity.GetUUID())](const UITween& t) { return t.Element == id; });
	}

	void UISystem::Focus(Scene&, const std::string& element) { s_FocusRequest = element; s_HasFocusRequest = true; }

	std::string UISystem::Focused(Scene& scene) {
		Entity entity = GameUI::FocusState().ID ? scene.GetEntityByUUID(GameUI::FocusState().ID) : Entity{};
		return entity ? entity.GetComponent<TagComponent>().Tag : std::string();
	}

	void UISystem::Reset() {
		s_Actions.clear();
		s_Tweens.clear();
		s_PointerOver = s_Typing = s_HasFocusRequest = false;
		GameUI::FocusState() = {};
		UIData::Clear();
		// Scripts use them in Start, before the first frame is drawn
		LoadTranslations();
		UIData::SetFallback(SavedValue);
	}

	Ref<Scene> UISystem::CopyInterface(Scene& scene) {
		Ref<Scene> copy = CreateRef<Scene>();
		for (auto h : scene.GetAllEntitiesWith<TagComponent>()) {
			Entity from{ h, &scene };
			if (!from.HasComponent<Element>() && !from.HasComponent<UICanvasComponent>()) continue;
			Entity to = copy->CreateEntityWithUUID(from.GetUUID(), from.GetComponent<TagComponent>().Tag);
			to.GetComponent<TransformComponent>() = from.GetComponent<TransformComponent>();
			if (from.HasComponent<Element>()) to.AddComponent<Element>(from.GetComponent<Element>());
			if (from.HasComponent<UICanvasComponent>()) to.AddComponent<UICanvasComponent>(from.GetComponent<UICanvasComponent>());
			if (from.HasComponent<RelationshipComponent>()) to.AddOrReplaceComponent<RelationshipComponent>(from.GetComponent<RelationshipComponent>());
		}
		return copy;
	}

}
