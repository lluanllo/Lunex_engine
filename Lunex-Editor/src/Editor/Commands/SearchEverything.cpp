#include "stpch.h"
#include "SearchEverything.h"

#include "Editor/Entities/EntityIcons.h"
#include "Panels/ContentBrowser/AssetFileTypes.h"
#include "Panels/ContentBrowser/ContentBrowserPanel.h"
#include "Panels/MenuBarPanel.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

namespace Lunex {

	namespace {
		constexpr const char* kPopup = "SearchEverything";
		constexpr size_t kMostFiles = 6000;

		std::string Text(const std::filesystem::path& path) {
			const std::u8string text = path.generic_u8string();
			return std::string(text.begin(), text.end());
		}
	}

	void SearchEverything::Gather(const MenuBarPanel& menus, Scene* scene, ContentBrowserPanel& browser) {
		m_Items.clear();
		m_Shortcuts.clear();
		m_Shortcuts.reserve(128);   // (they must not move)

		for (const char* menu : MenuBarPanel::Menus) {
			for (MenuEntry& entry : menus.GetEntries(menu)) {
				UI::PickerItem item;
				item.Category = menu;
				item.Name = entry.Name;
				item.Help = entry.Help;
				item.Symbol = entry.Symbol;
				item.Pick = std::move(entry.Run);
				item.Enabled = entry.Enabled;
				item.Checked = entry.Checked;
				if (!entry.Shortcut.empty() && m_Shortcuts.size() < m_Shortcuts.capacity()) item.Shortcut = m_Shortcuts.emplace_back(std::move(entry.Shortcut)).c_str();
				m_Items.push_back(std::move(item));
			}
		}

		if (scene) {
			for (const auto handle : scene->GetAllEntitiesWith<TagComponent>()) {
				Entity entity{ handle, scene };
				UI::PickerItem item;
				item.Category = "Entities";
				item.Name = entity.GetComponent<TagComponent>().Tag;
				item.Help = EntityIcons::KindOf(entity);
				item.Symbol = EntityIcons::IconOf(entity);
				item.Color = EntityIcons::ColorOf(item.Symbol);
				item.Pick = [this, entity] { if (OnEntity) OnEntity(entity); };
				m_Items.push_back(std::move(item));
			}
		}

		const std::filesystem::path assets = Project::GetActive() ? Project::GetActiveAssetDirectory() : std::filesystem::path();
		std::error_code error;
		size_t files = 0;
		if (!assets.empty())
			for (auto it = std::filesystem::recursive_directory_iterator(assets, std::filesystem::directory_options::skip_permission_denied, error); !error && it != std::filesystem::recursive_directory_iterator() && files < kMostFiles; it.increment(error)) {
				std::error_code wrong;
				if (!it->is_regular_file(wrong)) continue;
				const std::filesystem::path& path = it->path();
				const std::string extension = AssetFileTypes::Extension(path);
				const auto& type = AssetFileTypes::TypeOf(path);
				if (std::string_view(type.Label) == "FILE") continue;
				UI::PickerItem item;
				item.Category = "Files";
				item.Name = AssetFileTypes::DisplayName(path);
				item.Help = Text(path.parent_path().lexically_relative(assets));
				if (item.Help == ".") item.Help = "Assets";
				item.Symbol = type.Icon;
				item.Color = type.Color.ToImU32();
				const bool show = AssetFileTypes::IsImage(extension) || AssetFileTypes::IsHDR(extension) || std::string_view(type.Label) == "MESH";
				item.Pick = [&browser, path, show] {
					browser.Reveal(path);
					if (!show) browser.OpenAsset(path);
				};
				m_Items.push_back(std::move(item));
				files++;
			}
	}

	void SearchEverything::OnImGuiRender(const MenuBarPanel& menus, Scene* scene, ContentBrowserPanel& browser) {
		if (m_Open) {
			m_Open = false;
			Gather(menus, scene, browser);
			ImGui::OpenPopup(kPopup);
		}
		if (!UI::PickerMenu::Begin(kPopup, true)) {
			if (!m_Items.empty()) { m_Items.clear(); m_Shortcuts.clear(); }
			return;
		}
		UI::PickerMenu::Draw(kPopup, "Search commands, entities and files...", m_Items);
		UI::PickerMenu::End();
	}

}
