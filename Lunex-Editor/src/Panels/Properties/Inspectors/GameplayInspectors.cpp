#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Gameplay/GameplayTags.h"
#include "Input/Gamepad.h"
#include "Input/KeyNames.h"
#include "Scene/Components.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>

// Gameplay tags and interaction

namespace Lunex::Inspectors {

	namespace {
		bool Contains(const std::string& text, const std::string& part) {
			return std::search(text.begin(), text.end(), part.begin(), part.end(), [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); }) != text.end();
		}
	}

	void DrawGameplayTags(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<GameplayTagsComponent>("Gameplay Tags", entity, [entity](auto& c) {
			ComponentDrawer::BeginIndent();

			// ---- The ones it has
			const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
			const float h = ImGui::GetFrameHeight();
			int remove = -1;
			for (int i = 0; i < static_cast<int>(c.Tags.size()); i++) {
				const std::string& tag = c.Tags[static_cast<size_t>(i)];
				const ImVec2 text = ImGui::CalcTextSize(tag.c_str());
				const float w = text.x + h + 10.0f;
				if (i > 0 && ImGui::GetItemRectMax().x + 5.0f + w <= right) ImGui::SameLine(0.0f, 5.0f);
				ImGui::PushID(i);
				const ImVec2 p = ImGui::GetCursorScreenPos();
				if (ImGui::InvisibleButton("##chip", ImVec2(w, h)) && ImGui::GetMousePos().x > p.x + w - h) remove = i;
				const bool hovered = ImGui::IsItemHovered(), close = hovered && ImGui::GetMousePos().x > p.x + w - h;
				ImDrawList* dl = ImGui::GetWindowDrawList();
				dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(245, 209, 92, hovered ? 62 : 42), h * 0.5f);
				dl->AddText(ImVec2(p.x + 10.0f, p.y + (h - text.y) * 0.5f), IM_COL32(245, 218, 130, 255), tag.c_str());
				const ImVec2 x(p.x + w - h * 0.55f, p.y + h * 0.5f);
				const ImU32 color = IM_COL32(245, 218, 130, close ? 255 : 130);
				dl->AddLine(ImVec2(x.x - 3.0f, x.y - 3.0f), ImVec2(x.x + 3.0f, x.y + 3.0f), color, 1.4f);
				dl->AddLine(ImVec2(x.x + 3.0f, x.y - 3.0f), ImVec2(x.x - 3.0f, x.y + 3.0f), color, 1.4f);
				if (close) ImGui::SetTooltip("Remove");
				ImGui::PopID();
			}
			if (remove >= 0) c.Tags.erase(c.Tags.begin() + remove);

			// ---- A new one, or one that others of the scene have
			static char s_New[96] = "";
			ImGui::SetNextItemWidth(-1.0f);
			const bool enter = ImGui::InputTextWithHint("##newtag", "Add a tag: Enemy, Enemy.Flying...", s_New, sizeof(s_New), ImGuiInputTextFlags_EnterReturnsTrue);
			const bool typing = ImGui::IsItemActive();
			if (enter && s_New[0]) {
				for (size_t start = 0; std::string(s_New).size() > start;) {
					const std::string all = s_New;
					const size_t end = std::min(all.find(',', start), all.size());
					GameplayTags::Add(entity, all.substr(start, end - start));
					start = end + 1;
				}
				s_New[0] = 0;
				ImGui::SetKeyboardFocusHere(-1);
			}
			static bool s_Open = false;
			if (typing) s_Open = true;
			if (s_Open) {
				const std::string typed = s_New;
				bool hovered = false, any = false;
				for (const std::string& tag : GameplayTags::Used(*entity.GetScene())) {
					if (std::find(c.Tags.begin(), c.Tags.end(), tag) != c.Tags.end() || (!typed.empty() && !Contains(tag, typed))) continue;
					any = true;
					ImGui::PushID(tag.c_str());
					if (ImGui::Selectable(tag.c_str())) { GameplayTags::Add(entity, tag); s_New[0] = 0; }
					hovered |= ImGui::IsItemHovered();
					ImGui::PopID();
				}
				if (!typing && !hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) s_Open = false;
				if (!any && !typing) s_Open = false;
			}
			ComponentDrawer::EndIndent();
		});
	}

	void DrawInteractable(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<InteractableComponent>("Interactable", entity, [entity](auto& c) {
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Enabled", c.Enabled);
			PropertyText("Prompt", c.Prompt);
			PropertyFloat("Distance", c.Distance, 0.05f, 0.0f, 1000.0f, "From how far it can be used. 0: the reach of the Interactor");
			PropertyFloat("Hold Time", c.HoldTime, 0.05f, 0.0f, 60.0f, "Seconds that the key has to be held. 0: a press");
			PropertyVec3("Offset", c.Offset, 0.01f, "The point to look at, from the entity");
			PropertyInt("Priority", c.Priority, 0.1f, -100, 100, "The highest one wins when several are in reach");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Limits");
			ComponentDrawer::BeginIndent();
			PropertyText("Required Tag", c.RequiredTag);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Gameplay tag that who uses it must have (Key.Red)");
			PropertyCheckbox("Only Once", c.Once);
			if (!c.Once) PropertyFloat("Cooldown", c.Cooldown, 0.05f, 0.0f, 3600.0f, "Seconds until it can be used again");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Event (without scripts)");
			ComponentDrawer::BeginIndent();
			PropertyText("Send Event", c.Event);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Runs the Custom Event with this name (blueprints) and OnEvent (C++ scripts)");
			if (!c.Event.empty()) PropertyEntity("To", entity.GetScene(), c.EventTarget, "This entity", false);
			ComponentDrawer::EndIndent();
		});
	}

	void DrawInteractor(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<InteractorComponent>("Interactor", entity, [](auto& c) {
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Enabled", c.Enabled);
			PropertyFloat("Reach", c.Reach, 0.05f, 0.0f, 1000.0f, "Meters from its eyes");
			PropertySlider("View Angle", c.ViewAngle, 1.0f, 360.0f, "%.0f", "The whole cone where it looks (degrees)");
			PropertyCheckbox("Use Camera", c.UseCamera, "Looks where the main camera looks; off: where the entity looks (-Z)");
			PropertyCheckbox("Needs Sight", c.NeedsSight, "Nothing solid in between");
			PropertyVec3("Eyes", c.Eyes, 0.01f, "From the entity");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Input");
			ComponentDrawer::BeginIndent();
			const auto pick = [](const char* label, std::string& value, std::vector<std::string> options, bool none) {
				if (none) options.insert(options.begin(), "None");
				const auto it = std::find(options.begin(), options.end(), value);
				int index = it == options.end() ? 0 : static_cast<int>(it - options.begin());
				if (PropertyDropdown(label, index, options)) value = none && index == 0 ? std::string() : options[static_cast<size_t>(index)];
			};
			pick("Key", c.Key, KeyNames::All(), false);
			pick("Gamepad Button", c.Button, Gamepad::ButtonNames(), true);
			TextColored(Colors::TextMuted(), "  Interface: {interact.prompt}, {interact.key},");
			TextColored(Colors::TextMuted(), "  interact.available, interact.progress");
			ComponentDrawer::EndIndent();
		});
	}

}
