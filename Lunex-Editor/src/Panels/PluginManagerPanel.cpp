#include "stpch.h"
#include "PluginManagerPanel.h"

#include "Plugins/PluginManager.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		void List(const char* label, const std::vector<std::string>& items) {
			if (items.empty()) return;
			std::string text;
			for (const std::string& i : items) text += (text.empty() ? "" : ", ") + i;
			ImGui::TextDisabled("%s", label);
			ImGui::SameLine(110.0f);
			ImGui::TextWrapped("%s", text.c_str());
		}
	}

	void PluginManagerPanel::OnImGuiRender() {
		if (!m_Open) return;
		ImGui::SetNextWindowSize(ImVec2(620.0f, 480.0f), ImGuiCond_FirstUseEver);
		if (!ImGui::Begin("Plugins", &m_Open)) { ImGui::End(); return; }

		const auto& plugins = Plugins::GetPlugins();
		if (plugins.empty()) ImGui::TextDisabled("This project has no plugins (Assets/Plugins/<Name>/<Name>.luplugin).");

		std::string reload, toggle;
		bool toggleTo = false;
		for (const Plugins::PluginInfo& p : plugins) {
			ImGui::PushID(p.Name.c_str());
			bool enabled = p.Enabled;
			if (ImGui::Checkbox("##enabled", &enabled)) { toggle = p.Name; toggleTo = enabled; }
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Enabled: loaded in the editor and taken into games");
			ImGui::SameLine();
			const bool open = ImGui::TreeNodeEx("##plugin", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_AllowOverlap, "%s  %s", p.Name.c_str(), p.Version.c_str());
			const ImVec4 color = !p.Errors.empty() ? ImVec4(0.95f, 0.4f, 0.35f, 1.0f) : p.Loaded ? ImVec4(0.45f, 0.85f, 0.45f, 1.0f) : ImVec4(0.6f, 0.6f, 0.6f, 1.0f);
			ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 170.0f);
			ImGui::TextColored(color, "%s", !p.Errors.empty() ? "Errors" : p.Loaded ? "Loaded" : p.Enabled ? "Not loaded" : "Disabled");
			ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 70.0f);
			if (ImGui::SmallButton("Reload")) reload = p.Name;
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Compile its sources again and load it");
			if (open) {
				if (!p.Description.empty()) ImGui::TextWrapped("%s", p.Description.c_str());
				if (!p.Author.empty()) { ImGui::TextDisabled("Author"); ImGui::SameLine(110.0f); ImGui::TextUnformatted(p.Author.c_str()); }
				ImGui::TextDisabled("Folder"); ImGui::SameLine(110.0f); ImGui::TextWrapped("%s", p.Folder.generic_string().c_str());
				if (p.EditorOnly) { ImGui::TextDisabled("Editor only"); ImGui::SameLine(110.0f); ImGui::TextUnformatted("left out of games"); }
				List("Services", p.Services);
				List("Commands", p.Commands);
				List("Nodes", p.Nodes);
				List("Menu", p.MenuItems);
				for (const std::string& e : p.Errors) {   // compiler lines are long: wrapped
					ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.4f, 0.35f, 1.0f));
					ImGui::TextWrapped("%s", e.c_str());
					ImGui::PopStyleColor();
				}
				ImGui::TreePop();
			}
			ImGui::Separator();
			ImGui::PopID();
		}
		// (changed after the loop: the list changes with them)
		if (!toggle.empty() && !Plugins::SetEnabled(toggle, toggleTo)) { m_Message = "Could not change " + toggle; m_MessageIsError = true; }
		if (!reload.empty()) {
			const bool ok = Plugins::Reload(reload);
			m_Message = ok ? reload + " reloaded" : reload + " did not load";
			m_MessageIsError = !ok;
		}

		ImGui::Spacing();
		ImGui::TextUnformatted("New plugin");
		ImGui::SetNextItemWidth(220.0f);
		const bool enter = ImGui::InputTextWithHint("##newplugin", "Name (letters, digits, _)", m_NewName, sizeof(m_NewName), ImGuiInputTextFlags_EnterReturnsTrue);
		ImGui::SameLine();
		if ((ImGui::Button("Create") || enter) && m_NewName[0]) {
			std::string error;
			if (Plugins::Create(m_NewName, error)) { m_Message = std::string("Created Plugins/") + m_NewName; m_MessageIsError = false; m_NewName[0] = '\0'; }
			else { m_Message = error; m_MessageIsError = true; }
		}
		if (!m_Message.empty()) ImGui::TextColored(m_MessageIsError ? ImVec4(0.95f, 0.4f, 0.35f, 1.0f) : ImVec4(0.6f, 0.85f, 0.6f, 1.0f), "%s", m_Message.c_str());
		ImGui::End();
	}

}
