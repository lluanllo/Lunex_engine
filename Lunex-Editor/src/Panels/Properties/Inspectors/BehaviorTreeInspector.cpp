#include "stpch.h"
#include "Panels/Properties/Inspectors.h"
#include "UI/Controls/ContextMenu.h"

#include "AI/BehaviorRun.h"
#include "Panels/BehaviorTreePanel.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Systems/BehaviorSystem.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Graph/NodeWidgets.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <cstdlib>

// Behavior tree: its file, the values of this entity, what it is doing

namespace Lunex::Inspectors {

	namespace {
		void DrawValue(Scene* scene, const AI::BlackboardKey& key, std::map<std::string, std::string>& values) {
			using namespace UI;
			const auto it = values.find(key.Name);
			const bool changed = it != values.end();
			if (key.Type == "Entity") {
				uint64_t id = changed ? std::strtoull(it->second.c_str(), nullptr, 10) : 0;
				if (PropertyEntity(key.Name.c_str(), scene, id, "None", false)) {
					if (id) values[key.Name] = std::to_string(id);
					else values.erase(key.Name);
				}
				return;
			}
			std::string text = changed ? it->second : key.Default;
			BeginPropertyRow(key.Name, changed ? "Changed on this entity (right-click to reset)" : nullptr);
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (VariableField(("##" + key.Name).c_str(), key.Type, text)) values[key.Name] = text;
			if (changed && UI::ContextMenu::BeginForLastItem(("##reset" + key.Name).c_str())) {
				if (UI::ContextMenu::Item("Reset to the value of the tree", UI::Icon::Undo)) values.erase(key.Name);
				UI::ContextMenu::End();
			}
			EndPropertyRow();
		}
	}

	void DrawBehaviorTree(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<BehaviorTreeComponent>("Behavior Tree", entity, [entity](auto& c) mutable {
			ComponentDrawer::BeginIndent();
			PropertyAssetPath("Tree", c.Tree, { AI::BehaviorExtension });
			const auto tree = c.Tree.empty() ? nullptr : AI::BehaviorTree::GetOrLoad(Project::ResolveAssetPath(c.Tree));
			if (tree) {
				if (ButtonBlock("Edit Behavior Tree", ButtonVariant::Primary)) BehaviorTreePanel::Open(tree->Path, entity);
			}
			else {
				if (!c.Tree.empty()) TextWrapped("There is no such file.", TextVariant::Muted);
				else TextWrapped("What this entity does by itself: patrol, look for the player, chase, attack...", TextVariant::Muted);
				if (ButtonBlock("Create Behavior Tree", ButtonVariant::Primary)) {
					const std::filesystem::path folder = Project::GetActive() ? Project::GetActiveAssetDirectory() / "Behaviors" : std::filesystem::path("Behaviors");
					std::string name = entity.GetName();
					for (char& ch : name) if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '_' && ch != '-') ch = '_';
					const auto path = BehaviorTreePanel::CreateIn(folder, name.empty() ? "Behavior" : name);
					if (!path.empty()) { c.Tree = BehaviorTreePanel::Stored(path); BehaviorTreePanel::Open(path, entity); }
				}
			}
			PropertyCheckbox("Enabled", c.Enabled, "Off: it stops what it was doing");
			PropertyCheckbox("Show State", c.ShowState, "What it is doing, over the entity, in Play (Debug Draw)");
			if (AI::BehaviorRun* run = BehaviorSystem::Of(entity)) {
				const std::string doing = run->Current();
				TextColored(Colors::Success(), "  %s", doing.empty() ? "Nothing to do" : doing.c_str());
			}
			ComponentDrawer::EndIndent();

			bool header = false;
			if (tree) for (const AI::BlackboardKey& key : tree->Keys) {
				if (!key.Exposed) continue;
				if (!header) { ComponentDrawer::DrawSectionHeader("", "Blackboard"); ComponentDrawer::BeginIndent(); header = true; }
				DrawValue(entity.GetScene(), key, c.Values);
			}
			if (header) ComponentDrawer::EndIndent();
		});
	}

}
