#include "stpch.h"
#include "PropertyFields.h"
#include "UI/Icons/Icons.h"

#include "PickerMenu.h"
#include "UIText.h"
#include "Panels/ContentBrowser/AssetFileTypes.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"

#include <imgui.h>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>

namespace Lunex::UI {

	// Asset slot: shows the file name, accepts a drop from the Content Browser
	// The files of the project that fit in an asset slot, by folder. Read when the menu opens
	bool PickAsset(std::initializer_list<const char*> extensions, std::string& path) {
		static std::vector<std::string> s_Files;
		static ImGuiID s_For = 0;
		const ImGuiID id = ImGui::GetID("PickAsset");
		if (!PickerMenu::Begin("PickAsset")) {
			if (s_For == id) s_For = 0;
			return false;
		}
		if (s_For != id) {
			s_For = id;
			s_Files.clear();
			const std::filesystem::path assets = Project::GetActiveAssetDirectory();
			std::error_code error;
			for (std::filesystem::recursive_directory_iterator it(assets, std::filesystem::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error)) {
				const std::string ext = AssetFileTypes::Extension(it->path());
				for (const char* e : extensions) if (ext == e) { s_Files.push_back(std::filesystem::relative(it->path(), assets, error).generic_string()); break; }
			}
			// (the items of a category go together)
			std::sort(s_Files.begin(), s_Files.end(), [](const std::string& a, const std::string& b) {
				const std::filesystem::path x(a), y(b);
				return std::pair(x.parent_path(), x.filename()) < std::pair(y.parent_path(), y.filename());
			});
		}
		std::string chosen;
		std::vector<PickerItem> items;
		items.reserve(s_Files.size());
		for (const std::string& f : s_Files) {
			const std::filesystem::path p(f);
			const auto& type = AssetFileTypes::TypeOf(p);
			std::string folder = p.parent_path().generic_string();
			items.push_back({ folder.empty() ? "Assets" : folder, AssetFileTypes::DisplayName(p), f, type.Icon, type.Color.ToImU32(), [&chosen, &f] { chosen = f; } });
		}
		if (items.empty()) TextStyled("There is none in the project yet", TextVariant::Muted);
		else PickerMenu::Draw("PickAsset", "Search the project...", items);
		PickerMenu::End();
		if (chosen.empty()) return false;
		path = chosen;
		return true;
	}
	std::string StoredAssetPath(const std::filesystem::path& path) {
		std::filesystem::path p = path;
		if (Project::GetActive()) {
			std::error_code ec;
			const auto rel = std::filesystem::relative(p, Project::GetActiveAssetDirectory(), ec);
			if (!ec && !rel.empty() && rel.native()[0] != '.') p = rel;
		}
		return p.generic_string();
	}

	bool PropertyAssetPath(const char* label, std::string& path, std::initializer_list<const char*> extensions) {
		using namespace UI;
		bool changed = false;
		BeginPropertyRow(label);
		const std::string shown = path.empty() ? std::string("Choose...") : std::filesystem::path(path).filename().string();
		ImGui::PushID(label);
		const float clearW = path.empty() ? 0.0f : ImGui::GetFrameHeight();
		if (ImGui::Button(shown.c_str(), ImVec2(ImGui::GetContentRegionAvail().x - clearW - (clearW > 0 ? 4.0f : 0.0f), 0)) && Project::GetActive()) ImGui::OpenPopup("PickAsset");
		if (ImGui::IsItemHovered() && !path.empty()) ImGui::SetTooltip("%s", path.c_str());
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
				auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
				std::string ext = data->Extension;
				std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
				for (const char* e : extensions) {
					if (ext != e) continue;
					path = StoredAssetPath(data->FilePath);
					changed = true;
				}
			}
			ImGui::EndDragDropTarget();
		}
		if (!path.empty()) {
			ImGui::SameLine(0, 4);
			if (UI::RemoveButton()) { path.clear(); changed = true; }
		}
		changed |= PickAsset(extensions, path);
		ImGui::PopID();
		EndPropertyRow();
		return changed;
	}

	bool PropertyRange(const char* label, glm::vec2& range, float speed, const char* tooltip) {
		using namespace UI;
		glm::vec2 v = range;
		if (PropertyVec2(label, v, speed, tooltip)) { range = glm::vec2(std::min(v.x, v.y), std::max(v.x, v.y)); return true; }
		return false;
	}

	bool PropertyRGBA(const char* label, glm::vec4& color) {
		UI::Color c(color);
		if (UI::PropertyColor4(label, c)) { color = glm::vec4(c.r, c.g, c.b, c.a); return true; }
		return false;
	}

	// Entity picker: drop from the hierarchy, or choose from the list
	bool PropertyEntity(const char* label, Scene* scene, uint64_t& id, const char* none, bool onlyBodies) {
		bool changed = false;
		Entity current = id ? scene->GetEntityByUUID(UUID(id)) : Entity{};
		std::string name = current ? current.GetName() : (id ? "(missing)" : none);
		UI::BeginPropertyRow(label);
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::BeginCombo((std::string("##") + label).c_str(), name.c_str())) {
			if (ImGui::Selectable(none, id == 0)) { id = 0; changed = true; }
			for (auto e : scene->GetAllEntitiesWith<TagComponent, IDComponent>()) {
				Entity entity{ e, scene };
				if (onlyBodies && !entity.HasComponent<Rigidbody3DComponent>()) continue;
				ImGui::PushID(static_cast<int>(static_cast<uint32_t>(e)));
				const uint64_t other = static_cast<uint64_t>(entity.GetUUID());
				if (ImGui::Selectable(entity.GetName().c_str(), other == id)) { id = other; changed = true; }
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ENTITY_NODE")) {
				Entity dropped = *static_cast<const Entity*>(payload->Data);
				if (dropped) { id = static_cast<uint64_t>(dropped.GetUUID()); changed = true; }
			}
			ImGui::EndDragDropTarget();
		}
		UI::EndPropertyRow();
		return changed;
	}

	void PropertyDragVec2(const char* label, glm::vec2& v, float speed) {
		UI::BeginPropertyRow(label);
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::DragFloat2((std::string("##") + label).c_str(), glm::value_ptr(v), speed);
		UI::EndPropertyRow();
	}
	void PropertyDragInt(const char* label, int& v, int min, int max) {
		UI::BeginPropertyRow(label);
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::DragInt((std::string("##") + label).c_str(), &v, 0.2f, min, max);
		UI::EndPropertyRow();
	}
	void PropertyColorAlpha(const char* label, glm::vec4& c) {
		UI::BeginPropertyRow(label);
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::ColorEdit4((std::string("##") + label).c_str(), glm::value_ptr(c), ImGuiColorEditFlags_AlphaBar);
		UI::EndPropertyRow();
	}
	bool PropertyText(const char* label, std::string& text, bool multiline) {
		char buffer[2048];
		strncpy_s(buffer, text.c_str(), sizeof(buffer) - 1);
		UI::BeginPropertyRow(label);
		bool changed;
		if (multiline) changed = ImGui::InputTextMultiline((std::string("##") + label).c_str(), buffer, sizeof(buffer), ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 3.5f));
		else {
			ImGui::SetNextItemWidth(-FLT_MIN);
			changed = ImGui::InputText((std::string("##") + label).c_str(), buffer, sizeof(buffer));
		}
		UI::EndPropertyRow();
		if (changed) text = buffer;
		return changed;
	}

}
