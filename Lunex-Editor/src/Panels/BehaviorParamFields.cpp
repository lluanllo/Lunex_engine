#include "stpch.h"
#include "UI/UICore.h"
#include "BehaviorParamFields.h"
#include "UI/Controls/ContextMenu.h"

#include "Audio/AudioAsset.h"
#include "Gameplay/GameplayTags.h"
#include "Panels/BehaviorTreePanel.h"
#include "Panels/ContentBrowser/AssetFileTypes.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Project/Project.h"
#include "Scene/Scene.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Graph/NodeWidgets.h"

#include <imgui.h>

#include <algorithm>
#include <cstdlib>

namespace Lunex::BehaviorFields {

	using Kind = AI::Param::Kind;

	namespace {
		const std::vector<std::string> kNumbers = { "Float", "Int", "Bool" };

		bool IsNumber(const std::string& text) {
			char* end = nullptr;
			std::strtof(text.c_str(), &end);
			return text.empty() || (end && *end == 0);
		}

		std::string Short(float v) { char b[32]; snprintf(b, sizeof(b), "%g", v); return b; }

		bool TextField(const char* hint, std::string& text, float width) {
			char buffer[512];
			strncpy_s(buffer, text.c_str(), sizeof(buffer) - 1);
			ImGui::SetNextItemWidth(width);
			if (!ImGui::InputTextWithHint("##text", hint, buffer, sizeof(buffer))) return false;
			text = buffer;
			return true;
		}

		// The keys with one of `types` (none: all of them), and one to make another
		bool KeyItems(AI::BehaviorTree& tree, const std::vector<std::string>& types, std::string& key) {
			bool changed = false;
			const auto fits = [&](const std::string& type) { return types.empty() || std::find(types.begin(), types.end(), type) != types.end(); };
			for (const AI::BlackboardKey& k : tree.Keys) {
				if (!fits(k.Type)) continue;
				if (ImGui::Selectable((k.Name + "##key").c_str(), k.Name == key)) { key = k.Name; changed = true; }
				ImGui::SameLine();
				ImGui::TextDisabled("%s", k.Type.c_str());
			}
			ImGui::Separator();
			for (const std::string& type : AI::BlackboardTypes())
				if (fits(type) && ImGui::Selectable(("+ New " + type).c_str())) {
					key = FreeKeyName(tree, NameFor(type));
					tree.Keys.push_back({ key, type, "", false });
					changed = true;
				}
			return changed;
		}

		bool KeyField(AI::BehaviorTree& tree, const AI::Param& p, std::string& key, float width) {
			const bool missing = !key.empty() && !tree.FindKey(key);
			if (missing) ImGui::PushStyleColor(ImGuiCol_Text, UI::Colors::Warning().ToImVec4());
			ImGui::SetNextItemWidth(width);
			const bool open = ImGui::BeginCombo("##keys", key.empty() ? "None" : key.c_str());
			if (missing) ImGui::PopStyleColor();
			if (missing && ImGui::IsItemHovered()) ImGui::SetTooltip("The blackboard has no such key");
			if (!open) return false;
			bool changed = false;
			if (ImGui::Selectable("None", key.empty())) { key.clear(); changed = true; }
			changed |= KeyItems(tree, p.Options, key);
			ImGui::EndCombo();
			return changed;
		}

		// A number, or the key that has it
		bool NumberField(AI::BehaviorTree& tree, const AI::Param& p, std::string& text, float width) {
			const float button = ImGui::GetFrameHeight();
			bool changed = false;
			if (IsNumber(text)) {
				float v = static_cast<float>(std::atof(text.c_str()));
				if (UI::ValueSlider("##number", p.Name.c_str(), &v, 0.0f, 0.0f, width - button - 2.0f)) {
					if (p.Max > p.Min) v = std::clamp(v, p.Min, p.Max);
					text = Short(v);
					changed = true;
				}
			}
			else {
				const bool missing = !tree.FindKey(text);
				ImGui::PushStyleColor(ImGuiCol_Text, missing ? UI::Colors::Warning().ToImVec4() : ImVec4(0.96f, 0.82f, 0.36f, 1.0f));
				if (ImGui::Button((p.Name + ":  {" + text + "}").c_str(), ImVec2(width - button - 2.0f, 0.0f))) ImGui::OpenPopup("##key");
				ImGui::PopStyleColor();
			}
			ImGui::SameLine(0.0f, 2.0f);
			if (ImGui::ArrowButton("##pick", ImGuiDir_Down)) ImGui::OpenPopup("##key");
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("A number, or a key of the blackboard");
			if (UI::ContextMenu::Begin("##key")) {
				if (UI::ContextMenu::CheckItem("A number", UI::Icon::Pencil, IsNumber(text)) && !IsNumber(text)) { text = IsNumber(p.Default) ? p.Default : "0"; changed = true; }
				ImGui::Separator();
				changed |= KeyItems(tree, kNumbers, text);
				UI::ContextMenu::End();
			}
			return changed;
		}

		// Several separated by commas; the arrow offers the ones of the scene
		bool TagField(std::string& text, Scene* scene, float width) {
			const float button = ImGui::GetFrameHeight();
			bool changed = TextField("Player, Enemy.Flying", text, width - button - 2.0f);
			ImGui::SameLine(0.0f, 2.0f);
			if (ImGui::ArrowButton("##pick", ImGuiDir_Down)) ImGui::OpenPopup("##tags");
			if (UI::ContextMenu::Begin("##tags")) {
				const auto tags = scene ? GameplayTags::Used(*scene) : std::vector<std::string>{};
				if (tags.empty()) ImGui::TextDisabled("No entity of the scene has Gameplay Tags");
				for (const std::string& tag : tags) if (UI::ContextMenu::CheckItem(tag.c_str(), UI::Icon::EntityEmpty, tag == text)) { text = tag; changed = true; }
				UI::ContextMenu::End();
			}
			return changed;
		}

		bool FileField(const char* hint, std::string& path, bool sound, float width) {
			bool changed = TextField(hint, path, width);
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const std::filesystem::path file = static_cast<const ContentBrowserPayload*>(payload->Data)->FilePath;
					const std::string ext = AssetFileTypes::Extension(file);
					if (sound ? ext == ".luaudio" || AudioAsset::IsAudioFile(ext) : ext == AI::BehaviorExtension) { path = BehaviorTreePanel::Stored(file); changed = true; }
				}
				ImGui::EndDragDropTarget();
			}
			if (!sound && !path.empty() && ImGui::Button("Open the tree", ImVec2(width, 0.0f))) BehaviorTreePanel::Open(Project::ResolveAssetPath(path));
			return changed;
		}

		bool ValueField(AI::BehaviorTree& tree, const AI::Param& p, const Graph::Node& node, std::string& text, float width) {
			const AI::BlackboardKey* key = tree.FindKey(AI::ParamText(node, p.Of));
			if (!key) { ImGui::TextDisabled("Pick the key first"); return false; }
			if (key->Type == "Entity") return TextField("Another key, or the name of an entity", text, width);
			ImGui::SetNextItemWidth(width);
			return UI::VariableField("##value", key->Type, text);
		}
	}

	const char* NameFor(const std::string& type) {
		return type == "Entity" ? "Target" : type == "Vector" ? "Place" : type == "Bool" ? "Alert" : type == "Int" ? "Count" : type == "String" ? "Text" : "Number";
	}

	std::string FreeKeyName(const AI::BehaviorTree& tree, const std::string& base) {
		std::string name = base;
		for (int i = 2; tree.FindKey(name); i++) name = base + " " + std::to_string(i);
		return name;
	}

	bool DrawParams(AI::BehaviorTree& tree, Graph::Node& node, Scene* scene, float width) {
		const AI::NodeDef* def = AI::FindBehavior(node.TypeName);
		if (!def) return false;
		bool changed = false;
		for (const AI::Param& p : def->Params) {
			if (p.Visible && !p.Visible(node)) continue;
			std::string text = AI::ParamText(node, p.Name);
			bool now = false;
			ImGui::PushID(p.Name.c_str());
			ImGui::BeginGroup();
			if (p.Type != Kind::Number && p.Type != Kind::Flag) ImGui::TextDisabled("%s", p.Name.c_str());
			switch (p.Type) {
				case Kind::Number: now = NumberField(tree, p, text, width); break;
				case Kind::Flag: { bool on = text == "1"; if (UI::Checkbox(p.Name.c_str(), &on)) { text = on ? "1" : "0"; now = true; } break; }
				case Kind::Choice:
					ImGui::SetNextItemWidth(width);
					if (ImGui::BeginCombo("##choice", text.c_str())) {
						for (const std::string& option : p.Options) if (ImGui::Selectable(option.c_str(), option == text)) { text = option; now = true; }
						ImGui::EndCombo();
					}
					break;
				case Kind::Key: now = KeyField(tree, p, text, width); break;
				case Kind::Value: now = ValueField(tree, p, node, text, width); break;
				case Kind::Vector: ImGui::SetNextItemWidth(width); now = UI::VariableField("##vector", "Vector", text); break;
				case Kind::Tag: now = TagField(text, scene, width); break;
				case Kind::Sound: now = FileField("Drop an audio asset here", text, true, width); break;
				case Kind::Tree: now = FileField("Drop a .lubehavior here", text, false, width); break;
				default: now = TextField("", text, width); break;
			}
			ImGui::EndGroup();
			if (!p.Help.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && !ImGui::IsAnyItemActive()) ImGui::SetTooltip("%s", p.Help.c_str());
			ImGui::PopID();
			if (now) { node.Properties[p.Name] = text; changed = true; }
		}
		return changed;
	}

}
