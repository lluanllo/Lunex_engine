#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PickerMenu.h"
#include "UI/Controls/PropertyFields.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/BoneAttachmentSystem.h"

#include <glm/glm.hpp>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstring>

// Bone Attachment: whose skeleton, which bone (by name, with search) and where in it. The gizmo moves it in the bone

namespace Lunex::Inspectors {

	namespace {
		// Left, right or the middle of the body, by the usual endings of its name
		const char* SideOf(std::string name) {
			std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			auto ends = [&](const char* end) { const std::string e(end); return name.size() > e.size() && name.compare(name.size() - e.size(), e.size(), e) == 0; };
			if (ends("_l") || ends(".l") || ends("-l") || name.find("left") != std::string::npos) return "Left";
			if (ends("_r") || ends(".r") || ends("-r") || name.find("right") != std::string::npos) return "Right";
			return "Body";
		}

		void DrawBoneSymbol(ImDrawList* list, ImVec2 at, float size, ImU32 color) {
			const ImVec2 a(at.x + size * 0.25f, at.y + size * 0.75f), b(at.x + size * 0.75f, at.y + size * 0.25f);
			list->AddLine(a, b, color, 2.0f);
			list->AddCircleFilled(a, size * 0.13f, color);
			list->AddCircleFilled(b, size * 0.13f, color);
		}

		bool PickBone(const std::vector<std::string>& bones, std::string& bone) {
			bool changed = false;
			UI::BeginPropertyRow("Bone", "It goes with this bone, and with all that moves it");
			ImGui::PushID("Bone");
			if (ImGui::Button(bone.empty() ? "Choose a bone..." : bone.c_str(), ImVec2(-FLT_MIN, 0.0f))) ImGui::OpenPopup("PickBone");
			if (UI::PickerMenu::Begin("PickBone")) {
				std::vector<UI::PickerItem> items;
				items.reserve(bones.size());
				for (const char* side : { "Body", "Left", "Right" })
					for (const std::string& name : bones)
						if (!std::strcmp(SideOf(name), side)) {
							UI::PickerItem item{ side, name, "", UI::Icon::File, IM_COL32(230, 200, 90, 255), [&bone, &changed, name] { bone = name; changed = true; } };
							item.DrawSymbol = DrawBoneSymbol;
							items.push_back(std::move(item));
						}
				UI::PickerMenu::Draw("PickBone", "Search bones...", items);
				UI::PickerMenu::End();
			}
			ImGui::PopID();
			UI::EndPropertyRow();
			return changed;
		}
	}

	void DrawBoneAttachment(Entity entity, InspectorContext& context) {
		using namespace UI;
		Scene* scene = context.ActiveScene;
		ComponentDrawer::Draw<BoneAttachmentComponent>("Bone Attachment", entity, [entity, scene](auto& c) mutable {
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Enabled", c.Enabled);
			PropertyEntity("Skeleton Of", scene, c.Target, "Its Parent", false);
			const Entity target = BoneAttachmentSystem::TargetOf(entity, c);
			const std::vector<std::string> bones = target ? BoneAttachmentSystem::BonesOf(target) : std::vector<std::string>();
			if (bones.empty()) {
				TextWrapped(c.Target ? "That entity has no skeleton: choose one with a rigged model." : "Choose who it goes with: an entity with a rigged model, or hang this one from it.", TextVariant::Warning);
				ComponentDrawer::EndIndent();
				return;
			}
			// A bone just chosen: it goes to it
			if (PickBone(bones, c.Bone)) { c.Offset = glm::vec3(0.0f); c.Rotation = glm::vec3(0.0f); c.Placed = false; }
			if (!c.Bone.empty()) {
				if (std::find(bones.begin(), bones.end(), c.Bone) == bones.end()) TextWrapped("That skeleton has no bone with this name.", TextVariant::Warning);
				PropertyVec3("Offset", c.Offset, 0.005f, "Metres, in the space of the bone");
				glm::vec3 degrees = glm::degrees(c.Rotation);
				if (PropertyVec3("Rotation", degrees, 0.5f, "Degrees, in the space of the bone")) c.Rotation = glm::radians(degrees);
				if (Button("Put On The Bone", ButtonVariant::Default, ButtonSize::Small)) { c.Offset = glm::vec3(0.0f); c.Rotation = glm::vec3(0.0f); }
				TextWrapped("Move and turn it with the gizmo: it keeps its place in the bone. Its size stays its own.", TextVariant::Muted);
			}
			ComponentDrawer::EndIndent();
		});
	}

}
