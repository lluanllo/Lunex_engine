#include "stpch.h"
#include "PrefabCard.h"

#include "Asset/PrefabLinks.h"
#include "Scene/Components.h"
#include "Scene/SceneSerializer.h"
#include "UI/LunexUI.h"

namespace Lunex {

	namespace {
		// "MaterialComponent/Color" -> "Material / Color"
		std::string Readable(std::string path) {
			if (const size_t at = path.find("Component"); at != std::string::npos && (path.find('/') == std::string::npos || at < path.find('/')))
				path.erase(at, 9);
			for (size_t at = path.find('/'); at != std::string::npos; at = path.find('/', at + 3)) path.replace(at, 1, " / ");
			return path;
		}
	}

	bool PrefabCard::Draw(Entity entity) {
		Entity root = PrefabLinks::RootOf(entity);
		if (!root) return false;
		// Not every frame, and only when something it depends on changed: comparing looks at the whole copy
		const uint64_t id = static_cast<uint64_t>(entity.GetUUID());
		if (id != m_Entity || ImGui::GetTime() - m_Time > 0.5) {
			m_Entity = id;
			m_Time = ImGui::GetTime();
			Scene& scene = *entity.GetScene();
			std::error_code error;
			std::string state = SceneSerializer::EntityToText(entity) + root.GetComponent<PrefabLinkComponent>().Version +
				std::to_string(scene.GetAllEntitiesWith<IDComponent>().size()) + ' ' + std::to_string(std::filesystem::last_write_time(PrefabLinks::FileOf(root), error).time_since_epoch().count());
			if (state != m_State) {
				m_State = std::move(state);
				m_Changes = PrefabLinks::ChangesOf(entity);
			}
		}

		bool acted = false;
		const std::filesystem::path file = PrefabLinks::FileOf(root);
		auto button = [](const char* label, const char* tooltip) {
			const bool clicked = UI::Button(label, UI::ButtonVariant::Default, UI::ButtonSize::Small);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tooltip);
			return clicked;
		};

		ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.09f, 0.14f, 0.18f, 1.0f));
		ImGui::BeginChild("##PrefabCard", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
		ImGui::TextColored(ImVec4(0.25f, 0.74f, 0.92f, 1.0f), "Prefab");
		ImGui::SameLine();
		if (ImGui::Selectable(file.filename().string().c_str()) && OnReveal) OnReveal(file);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nClick to show it in the content browser", file.string().c_str());

		if (button("Apply All", "Write everything this copy changed into the prefab file; the other copies follow.\nUndo restores the scene, not the file.")) { PrefabLinks::Apply(root); acted = true; }
		ImGui::SameLine();
		if (button("Revert All", "Give this copy the prefab's values again (entities you added stay)")) { PrefabLinks::Revert(root); acted = true; }
		ImGui::SameLine();
		if (button("Unlink", "Keep these entities as they are, no longer linked to the file")) { PrefabLinks::Unlink(root); acted = true; }

		if (m_Changes.empty()) ImGui::TextDisabled("No changes on this entity");
		for (size_t i = 0; i < m_Changes.size() && !acted; i++) {
			const std::string path = m_Changes[i];
			ImGui::PushID(static_cast<int>(i));
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(Readable(path).c_str());
			ImGui::SameLine(std::max(ImGui::GetContentRegionMax().x - 112.0f, 0.0f));
			if (button("Apply", "Write this change into the prefab file.\nUndo restores the scene, not the file.")) { PrefabLinks::Apply(entity, path); acted = true; }
			ImGui::SameLine();
			if (button("Revert", "Give this value the prefab's again")) { PrefabLinks::Revert(entity, path); acted = true; }
			ImGui::PopID();
		}
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::Spacing();
		if (acted) { m_Entity = 0; m_State.clear(); }
		return acted;
	}

}
