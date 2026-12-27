#include "stpch.h"
#include "UI/UICore.h"
#include "UI/Controls/ValueSlider.h"
#include "PluginManagerPanel.h"

#include "Panels/ContentBrowser/AssetFileOperations.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"
#include "Utils/PlatformUtils.h"
#include "../UI/UIComponents.h"
#include "../UI/UILayout.h"

#include <imgui.h>

#include <cstdio>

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

		constexpr const char* kImportTitle = "Import plugin";
		constexpr const char* kPackageFilter = "Lunex plugin (*.lxplugin)\0*.lxplugin\0";

		std::string SizeText(uint64_t bytes) {
			char text[32];
			if (bytes < 1024 * 1024) std::snprintf(text, sizeof(text), "%.1f KB", bytes / 1024.0);
			else std::snprintf(text, sizeof(text), "%.1f MB", bytes / (1024.0 * 1024.0));
			return text;
		}

		void Row(const char* label, const std::string& value) {
			if (value.empty()) return;
			ImGui::TextDisabled("%s", label);
			ImGui::SameLine(110.0f);
			ImGui::TextWrapped("%s", value.c_str());
		}
	}

	void PluginManagerPanel::ChoosePackage() {
		const std::string file = FileDialogs::OpenFile(kPackageFilter);
		if (!file.empty()) OpenPackage(file);
	}

	void PluginManagerPanel::OpenPackage(const std::filesystem::path& file) {
		m_Open = true;
		std::string error;
		m_PackageFile = file;
		if (!Plugins::ReadPackage(m_PackageFile, m_Package, error)) { Report(false, error); return; }
		m_Message.clear();
		m_OpenImport = true;
	}

	void PluginManagerPanel::ImportModal() {
		if (m_OpenImport) { UI::OpenPopup(kImportTitle); m_OpenImport = false; }
		if (!UI::BeginModal(kImportTitle, nullptr, UI::Size(480, 0))) return;

		// The plugin in the same folder, if the project has it
		std::error_code ec;
		const std::filesystem::path assets = Project::GetActive() ? Project::GetActive()->GetAssetDirectory() : std::filesystem::path();
		const std::filesystem::path target = assets / "Plugins" / m_Package.Folder;
		const bool exists = !assets.empty() && std::filesystem::exists(target, ec);
		const Plugins::PluginInfo* installed = nullptr;
		for (const Plugins::PluginInfo& p : Plugins::GetPlugins())
			if (exists && std::filesystem::equivalent(p.Folder, target, ec)) installed = &p;

		Row("Name", m_Package.Name);
		Row("Version", m_Package.Version);
		Row("Author", m_Package.Author);
		Row("About", m_Package.Description);
		Row("Files", std::to_string(m_Package.Files.size()) + ", " + SizeText(m_Package.TotalSize));
		Row("Folder", "Plugins/" + m_Package.Folder);
		if (m_Package.EditorOnly) Row("Editor only", "left out of games");

		ImGui::Spacing();
		ImGui::PushStyleColor(ImGuiCol_Text, UI::Colors::Warning().ToImVec4());
		ImGui::TextWrapped(m_Package.HasCode
			? "This plugin has C++ code that runs with the editor's permissions. Only install plugins from people you trust."
			: "Plugins can run code with the editor's permissions. Only install plugins from people you trust.");
		ImGui::PopStyleColor();
		if (!exists) ImGui::TextWrapped("It is installed disabled: enable it to compile and load it.");
		else {
			ImGui::TextWrapped("Already installed: version %s -> %s. Its folder is replaced.",
				installed ? installed->Version.c_str() : "unknown", m_Package.Version.c_str());
			if (installed && installed->Enabled) ImGui::TextWrapped("It is enabled: the new code runs as soon as it is replaced.");
		}
		ImGui::Spacing();

		if (UI::Button(exists ? "Replace" : "Install", UI::ButtonVariant::Primary)) {
			const std::string name = m_Package.Name;
			std::string error;
			// A loaded plugin keeps its folder in use
			if (exists) Plugins::UnloadAll();
			const bool ok = Plugins::InstallPackage(m_PackageFile, assets, exists, error);
			if (!assets.empty()) Plugins::LoadProject(assets);
			Report(ok, ok ? name + (exists ? " replaced" : " installed") : error);
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (UI::Button("Cancel")) ImGui::CloseCurrentPopup();
		UI::EndModal();
	}

	void PluginManagerPanel::OnImGuiRender() {
		if (!m_Open) return;
		ImGui::SetNextWindowSize(ImVec2(620.0f, 480.0f), ImGuiCond_FirstUseEver);
		if (!ImGui::Begin("Plugins", &m_Open)) { ImGui::End(); return; }

		const auto& plugins = Plugins::GetPlugins();
		if (plugins.empty()) ImGui::TextDisabled("This project has no plugins (Assets/Plugins/<Name>/<Name>.luplugin).");

		std::string reload, toggle, exportName;
		std::filesystem::path exportFolder;
		bool toggleTo = false;
		for (const Plugins::PluginInfo& p : plugins) {
			ImGui::PushID(p.Name.c_str());
			bool enabled = p.Enabled;
			if (UI::Checkbox("##enabled", &enabled)) { toggle = p.Name; toggleTo = enabled; }
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Enabled: loaded in the editor and taken into games");
			ImGui::SameLine();
			const bool open = ImGui::TreeNodeEx("##plugin", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_AllowOverlap, "%s  %s", p.Name.c_str(), p.Version.c_str());
			const ImVec4 color = !p.Errors.empty() ? UI::Colors::Danger().ToImVec4() : p.Loaded ? UI::Colors::Success().ToImVec4() : UI::Colors::TextSecondary().ToImVec4();
			ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 280.0f);
			ImGui::TextColored(color, "%s", !p.Errors.empty() ? "Errors" : p.Loaded ? "Loaded" : p.Enabled ? "Not loaded" : "Disabled");
			ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 175.0f);
			if (ImGui::SmallButton("Edit")) AssetFiles::OpenCode(p.Module);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Its code, in Visual Studio with the solution of the project");
			ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 130.0f);
			if (ImGui::SmallButton("Export...")) exportName = p.Name, exportFolder = p.Folder;
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pack it in one file to import it in another project");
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
					ImGui::PushStyleColor(ImGuiCol_Text, UI::Colors::Danger().ToImVec4());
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
		if (!exportName.empty()) {
			std::string file = FileDialogs::SaveFile(kPackageFilter);
			if (!file.empty()) {
				if (std::filesystem::path(file).extension() != Plugins::kPackageExtension) file += Plugins::kPackageExtension;
				std::string error;
				const bool ok = Plugins::ExportPackage(exportFolder, file, error);
				Report(ok, ok ? exportName + " exported to " + file : error);
			}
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
		if (UI::Button("Import plugin...")) ChoosePackage();
		ImportModal();
		if (!m_Message.empty()) ImGui::TextColored((m_MessageIsError ? UI::Colors::Danger() : UI::Colors::Success()).ToImVec4(), "%s", m_Message.c_str());
		ImGui::End();
	}

}
