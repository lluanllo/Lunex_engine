#include "stpch.h"
#include "PropertyFields.h"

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
	bool PropertyAssetPath(const char* label, std::string& path, std::initializer_list<const char*> extensions) {
		using namespace UI;
		bool changed = false;
		BeginPropertyRow(label);
		const std::string shown = path.empty() ? std::string("(drop asset)") : std::filesystem::path(path).filename().string();
		ImGui::PushID(label);
		const float clearW = path.empty() ? 0.0f : ImGui::GetFrameHeight();
		ImGui::Button(shown.c_str(), ImVec2(ImGui::GetContentRegionAvail().x - clearW - (clearW > 0 ? 4.0f : 0.0f), 0));
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
				auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
				std::string ext = data->Extension;
				std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
				for (const char* e : extensions) {
					if (ext != e) continue;
					std::filesystem::path p(data->FilePath);
					if (Project::GetActive()) {
						std::error_code ec;
						auto rel = std::filesystem::relative(p, Project::GetActiveAssetDirectory(), ec);
						if (!ec && !rel.empty() && rel.native()[0] != '.') p = rel;
					}
					path = p.generic_string();
					changed = true;
				}
			}
			ImGui::EndDragDropTarget();
		}
		if (!path.empty()) {
			ImGui::SameLine(0, 4);
			if (ImGui::Button("x", ImVec2(clearW, 0))) { path.clear(); changed = true; }
		}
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
