#pragma once

/**
 * @file SearchEverything.h
 * @brief One box that finds everything by its name: the commands of the menus, the entities of the scene and the
 * files of the project. Picking a command runs it, an entity selects and frames it, a file opens in its editor
 * (images and models are shown in the content browser).
 */

#include "UI/Controls/PickerMenu.h"

#include <functional>
#include <string>
#include <vector>

namespace Lunex {

	class MenuBarPanel;
	class Scene;
	class Entity;
	class ContentBrowserPanel;

	class SearchEverything {
	public:
		std::function<void(Entity)> OnEntity;

		void Open() { m_Open = true; }
		void OnImGuiRender(const MenuBarPanel& menus, Scene* scene, ContentBrowserPanel& browser);

	private:
		void Gather(const MenuBarPanel& menus, Scene* scene, ContentBrowserPanel& browser);

		bool m_Open = false;
		std::vector<UI::PickerItem> m_Items;         // as they were when it was opened
		std::vector<std::string> m_Shortcuts;        // the items point to them
	};

}
