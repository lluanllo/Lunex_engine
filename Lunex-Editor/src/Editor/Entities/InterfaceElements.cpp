#include "stpch.h"
#include "InterfaceElements.h"

#include "EntityOperations.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	namespace {
		using UE = UIElementComponent;
		using ET = UE::ElementType;
		using AP = UE::AnchorPreset;

		const glm::vec4 kTrack(0.16f, 0.17f, 0.20f, 1.0f);

		// (A reference to a component is only good until the next element is added)
		struct Maker {
			Scene& S;
			EntityOperations& Ops;

			Entity Add(const std::string& name, ET type, glm::vec2 size, const char* text, Entity parent) {
				Entity e = S.CreateEntity(Ops.UniqueName(name));
				auto& ui = e.AddComponent<UE>();
				ui.Type = type;
				ui.Size = size;
				ui.Text = text;
				if (type == ET::Image) ui.Color = glm::vec4(1.0f);
				if (type == ET::Slider || type == ET::ProgressBar || type == ET::Toggle) ui.Color = kTrack;
				if (type == ET::Button || type == ET::InputField || type == ET::Dropdown) {   // seen over a panel
					ui.Color = { 0.20f, 0.22f, 0.27f, 1.0f };
					ui.HoverColor = { 0.28f, 0.31f, 0.38f, 1.0f };
					ui.PressedColor = { 0.14f, 0.15f, 0.19f, 1.0f };
				}
				if (type == ET::ScrollView) { ui.Layout = 2; ui.Padding = glm::vec4(16.0f, 16.0f, 24.0f, 16.0f); }
				if (type == ET::Dropdown) { ui.Options = "Low\nMedium\nHigh"; ui.TextAlign = 0; }
				if (type == ET::InputField) { ui.TextAlign = 0; ui.Placeholder = "Type here..."; }
				if (parent) S.SetParent(e, parent);
				return e;
			}
			UE& Of(Entity e) { return e.GetComponent<UE>(); }

			Entity Box(const char* name, glm::vec2 size, int layout, Entity parent) {
				Entity e = Add(name, ET::Panel, size, "", parent);
				UE& ui = Of(e);
				ui.Layout = layout;
				ui.Padding = glm::vec4(32.0f);
				ui.Spacing = glm::vec2(16.0f);
				return e;
			}
			// In a vertical container: as wide as it
			UE& Wide(Entity e) {
				UE& ui = Of(e);
				ui.Anchor = AP::Custom;
				ui.AnchorMin = { 0.0f, 0.0f };
				ui.AnchorMax = { 1.0f, 0.0f };
				return ui;
			}
			void Title(const char* text, float size, Entity parent) {
				UE& ui = Wide(Add("Title", ET::Text, { 400.0f, size * 1.4f }, text, parent));
				ui.Font = "SemiBold";
				ui.FontSize = size;
			}
			// A row without a look of its own
			Entity Row(const char* name, float height, Entity parent) {
				Entity e = Add(name, ET::Panel, { 600.0f, height }, "", parent);
				UE& ui = Wide(e);
				ui.Color = glm::vec4(0.0f);
				ui.Layout = 1;
				ui.ChildAlign = 3;
				ui.Spacing = glm::vec2(16.0f);
				return e;
			}

			// ---- Groups ----

			Entity MainMenu(Entity parent) {
				Entity menu = Box("Menu", { 520.0f, 100.0f }, 2, parent);
				Of(menu).FitHeight = true;
				Title("My Game", 64.0f, menu);
				const char* names[] = { "Play", "Options", "Quit" };
				for (int i = 0; i < 3; i++) {
					UE& b = Wide(Add(names[i], ET::Button, { 320.0f, 80.0f }, names[i], menu));
					b.HoverScale = 1.03f;
					b.PressScale = 0.98f;
					b.FocusFirst = i == 0;
					if (i == 2) b.Action = UE::ClickAction::QuitGame;
				}
				return menu;
			}

			Entity Options(Entity parent) {
				Entity menu = Box("Options Menu", { 760.0f, 100.0f }, 2, parent);
				Of(menu).FitHeight = true;
				Title("Options", 48.0f, menu);
				auto row = [&](const char* label, ET type, const char* variable) {
					Entity line = Row("Row", 64.0f, menu);
					UE& text = Of(Add(std::string(label) + " Label", ET::Text, { 240.0f, 48.0f }, label, line));
					text.TextAlign = 0;
					text.FontSize = 28.0f;
					UE& value = Of(Add(label, type, { 320.0f, type == ET::Slider ? 36.0f : 56.0f }, "", line));
					value.Grow = 1.0f;
					value.ValueBinding = variable;
					value.FontSize = 26.0f;
				};
				row("Music", ET::Slider, "options.music");
				row("Effects", ET::Slider, "options.effects");
				row("Quality", ET::Dropdown, "options.quality");
				row("Fullscreen", ET::Toggle, "options.fullscreen");
				UE& back = Wide(Add("Back", ET::Button, { 320.0f, 72.0f }, "Back", menu));
				back.Action = UE::ClickAction::HideElement;
				back.ActionTarget = menu.GetComponent<TagComponent>().Tag;
				back.FocusFirst = true;
				return menu;
			}

			Entity Dialog(Entity parent) {
				Entity shade = Add("Dialog", ET::Panel, { 0.0f, 0.0f }, "", parent);
				{
					UE& s = Of(shade);
					s.Anchor = AP::Stretch;
					s.Color = glm::vec4(0.0f, 0.0f, 0.0f, 0.6f);
					s.Rounding = 0.0f;
					s.Effect = UE::ShowEffect::Fade;
				}
				Entity box = Box("Box", { 720.0f, 100.0f }, 2, shade);
				Of(box).FitHeight = true;
				Of(box).Effect = UE::ShowEffect::Zoom;
				Title("Are you sure?", 44.0f, box);
				{
					UE& text = Wide(Add("Message", ET::Text, { 400.0f, 60.0f }, "What was not saved will be lost.", box));
					text.TextWrap = text.FitHeight = true;
					text.FontSize = 28.0f;
				}
				Entity row = Row("Buttons", 72.0f, box);
				const std::string name = shade.GetComponent<TagComponent>().Tag;
				for (const char* label : { "Cancel", "Accept" }) {
					UE& b = Of(Add(label, ET::Button, { 200.0f, 72.0f }, label, row));
					b.Grow = 1.0f;
					b.FocusFirst = label[0] == 'C';
					b.Action = UE::ClickAction::HideElement;
					b.ActionTarget = name;
				}
				return shade;
			}

			Entity Hud(Entity parent) {
				Entity hud = Add("HUD", ET::Panel, { 0.0f, 0.0f }, "", parent);
				Of(hud).Anchor = AP::Stretch;
				Of(hud).Color = glm::vec4(0.0f);
				UE& health = Of(Add("Health", ET::ProgressBar, { 420.0f, 36.0f }, "{health:0} / {max_health:0}", hud));
				health.Anchor = AP::BottomLeft;
				health.Position = { 40.0f, -40.0f };
				health.ValueBinding = "health / max_health";
				health.AccentColor = { 0.85f, 0.22f, 0.20f, 1.0f };
				health.FontSize = 22.0f;
				UE& score = Of(Add("Score", ET::Text, { 400.0f, 60.0f }, "Score {score:0000}", hud));
				score.Anchor = AP::TopRight;
				score.Position = { -40.0f, 30.0f };
				score.TextAlign = 2;
				score.TextOutline = 2.0f;
				UE& time = Of(Add("Timer", ET::Text, { 300.0f, 60.0f }, "{time:mm:ss}", hud));
				time.Anchor = AP::Top;
				time.Position = { 0.0f, 30.0f };
				time.Font = "Mono";
				time.TextOutline = 2.0f;
				return hud;
			}

			Entity Inventory(Entity parent) {
				Entity bag = Box("Inventory", { 560.0f, 100.0f }, 3, parent);
				{
					UE& b = Of(bag);
					b.Columns = 4;
					b.FitHeight = true;
					b.Spacing = glm::vec2(12.0f);
				}
				for (int i = 0; i < 12; i++) {
					UE& slot = Wide(Add("Slot", ET::Panel, { 110.0f, 110.0f }, "", bag));
					slot.Color = { 1.0f, 1.0f, 1.0f, 0.06f };
					slot.BorderSize = 2.0f;
					slot.BorderColor = { 1.0f, 1.0f, 1.0f, 0.12f };
					slot.DropTarget = true;
				}
				return bag;
			}

			// On a canvas that follows its entity (put it inside a character)
			Entity NameTag(Entity parent) {
				Entity canvas = S.CreateEntity(Ops.UniqueName("Name Tag"));
				auto& c = canvas.AddComponent<UICanvasComponent>();
				c.Space = UICanvasComponent::SpaceType::World;
				c.Reference = { 240.0f, 70.0f };
				c.WorldOffset = { 0.0f, 2.0f, 0.0f };
				if (parent && !InterfaceElements::IsInterface(parent)) {
					S.SetParent(canvas, parent);
					canvas.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f);
				}
				UE& name = Of(Add("Name", ET::Text, { 240.0f, 36.0f }, "Name", canvas));
				name.Anchor = AP::Top;
				name.FontSize = 28.0f;
				name.TextOutline = 2.0f;
				UE& life = Of(Add("Life", ET::ProgressBar, { 200.0f, 16.0f }, "", canvas));
				life.Anchor = AP::Bottom;
				life.Position = { 0.0f, -8.0f };
				life.Value = 0.7f;
				return canvas;
			}
		};
	}

	const std::vector<InterfaceElements::Kind>& InterfaceElements::Kinds() {
		static const std::vector<Kind> kinds = {
			{ "Canvas", "How a group of elements adapts to the screen: reference size, scale, order, or following an entity of the world", false, { 0.0f, 0.0f } },
			{ "Panel", "A box. With a layout, it places its children by itself", false, { 600.0f, 400.0f } },
			{ "Text", "A text. {score} shows a variable and #menu.play a translation", false, { 400.0f, 60.0f } },
			{ "Image", "A picture: stretched, fitted, cropped, nine slice or tiled", false, { 256.0f, 256.0f } },
			{ "Button", "Does something when it is clicked", false, { 320.0f, 80.0f } },
			{ "Toggle", "An option that is on or off", false, { 320.0f, 48.0f } },
			{ "Slider", "A value between two limits", false, { 400.0f, 40.0f } },
			{ "Progress Bar", "A bar or a ring that fills up", false, { 400.0f, 32.0f } },
			{ "Input Field", "A text the player writes", false, { 400.0f, 64.0f } },
			{ "Dropdown", "One of a list of options", false, { 320.0f, 64.0f } },
			{ "Scroll View", "A list longer than the place it has", false, { 500.0f, 400.0f } },
			{ "Main Menu", "Title and buttons in a column", true, { 520.0f, 400.0f } },
			{ "Options Menu", "Sliders, a dropdown and a toggle bound to variables", true, { 760.0f, 480.0f } },
			{ "Dialog", "A question over a darkened screen", true, { 0.0f, 0.0f } },
			{ "HUD", "Health, score and time from variables", true, { 0.0f, 0.0f } },
			{ "Inventory", "A grid of slots that accept dragged elements", true, { 560.0f, 420.0f } },
			{ "Name Tag", "A name and a life bar over an entity of the world", true, { 0.0f, 0.0f } },
		};
		return kinds;
	}

	Entity InterfaceElements::Create(Scene& scene, EntityOperations& ops, size_t kind, Entity parent) {
		if (kind >= Kinds().size()) return {};
		Maker m{ scene, ops };
		const Kind& k = Kinds()[kind];
		const std::string name = k.Name;
		Entity inside = IsInterface(parent) ? parent : Entity{};
		if (name == "Canvas") {
			Entity e = scene.CreateEntity(ops.UniqueName("Canvas"));
			e.AddComponent<UICanvasComponent>();
			return e;
		}
		if (name == "Main Menu") return m.MainMenu(inside);
		if (name == "Options Menu") return m.Options(inside);
		if (name == "Dialog") return m.Dialog(inside);
		if (name == "HUD") return m.Hud(inside);
		if (name == "Inventory") return m.Inventory(inside);
		if (name == "Name Tag") return m.NameTag(parent);
		static const std::pair<const char*, ET> types[] = {
			{ "Panel", ET::Panel }, { "Text", ET::Text }, { "Image", ET::Image }, { "Button", ET::Button }, { "Toggle", ET::Toggle }, { "Slider", ET::Slider },
			{ "Progress Bar", ET::ProgressBar }, { "Input Field", ET::InputField }, { "Dropdown", ET::Dropdown }, { "Scroll View", ET::ScrollView } };
		for (const auto& [label, type] : types)
			if (name == label) return m.Add(label, type, k.Size, type == ET::Text ? "Text" : type == ET::Button ? "Button" : type == ET::Toggle ? "Option" : "", inside);
		return {};
	}

	std::vector<UI::PickerItem> InterfaceElements::Items(const std::function<void(size_t)>& pick) {
		std::vector<UI::PickerItem> items;
		for (size_t i = 0; i < Kinds().size(); i++) {
			const Kind& kind = Kinds()[i];
			items.push_back({ kind.Template ? "Ready Made" : "Elements", kind.Name, kind.Description, kind.Template ? UI::Icon::Interface : UI::Icon::BoxSelect,
				kind.Template ? IM_COL32(242, 153, 74, 255) : IM_COL32(120, 180, 240, 255), [pick, i] { pick(i); } });
		}
		return items;
	}

	bool InterfaceElements::IsInterface(Entity e) { return e && (e.HasComponent<UIElementComponent>() || e.HasComponent<UICanvasComponent>()); }

	const char* InterfaceElements::TypeName(Entity e) {
		if (!e.HasComponent<UE>()) return "Canvas";
		static const char* names[] = { "Panel", "Text", "Image", "Button", "Toggle", "Slider", "Progress Bar", "Input Field", "Scroll View", "Dropdown" };
		return names[std::clamp(static_cast<int>(e.GetComponent<UE>().Type), 0, 9)];
	}

}
