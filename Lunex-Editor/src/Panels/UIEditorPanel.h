#pragma once

/**
 * @file UIEditorPanel.h
 * @brief The editor of the game interface: a canvas of any resolution where elements are added,
 * moved and resized, with the tree, the variables and the translations next to it.
 *
 * The selection is the one of the scene, so the Properties panel edits the options of an element.
 * "Try it" runs a copy of the interface: buttons, animations and bindings work without playing.
 */

#include "Editor/Entities/InterfaceElements.h"
#include "Scene/Entity.h"
#include "Viewport/InterfaceGizmo.h"

#include <functional>
#include <string>
#include <vector>

namespace Lunex {

	class Scene;
	class EntitySelection;
	class EntityOperations;

	class UIEditorPanel {
	public:
		UIEditorPanel(EntitySelection& selection, EntityOperations& operations) : m_Selection(selection), m_Operations(operations) {}

		void SetContext(const Ref<Scene>& scene, bool editing);
		void OnImGuiRender();
		void Toggle() { m_Open = !m_Open; }
		void Open() { m_Open = true; }
		// Dragging something: no undo step yet
		bool IsDragging() const { return m_Gizmo.IsDragging(); }

		std::function<uint64_t()> GameImage;   // texture of the viewport, for the background

	private:
		void DrawToolbar();
		void DrawAlign();
		void DrawCanvas();
		void DrawPreview(const glm::vec2& min, const glm::vec2& size, bool hovered);
		void HandleKeys();
		void HandleDrop(const glm::vec2& mouse);
		void DrawContextMenu();

		// ---- Interface/UIEditorSidebar.cpp
		void DrawPalette();
		void DrawTree();
		void DrawNode(Entity entity, const std::vector<Entity>& all);
		void CreateAt(size_t kind, const glm::vec2* screen);
		void MoveInOrder(int step);

		// ---- Interface/UIEditorData.cpp
		void DrawVariables();
		void DrawTranslations();

		void StartPreview();
		void StopPreview();
		glm::vec2 DeviceSize() const;

		EntitySelection& m_Selection;
		EntityOperations& m_Operations;
		Ref<Scene> m_Scene, m_Preview;
		InterfaceGizmo m_Gizmo;
		bool m_Open = false, m_Editing = true;

		int m_Device = 0;
		bool m_Portrait = false;
		glm::vec2 m_Custom{ 1920.0f, 1080.0f };
		float m_Zoom = 0.0f;                  // 0: fit the panel
		glm::vec2 m_Pan{ 0.0f };
		int m_Background = 0;                 // 0 dark, 1 light, 2 game
		bool m_Snap = true, m_Grid = false, m_Anchors = true;
		float m_GridSize = 10.0f;
		uint32_t m_Only = 0xFFFFFFFFu;        // only this one is shown
		std::vector<std::string> m_Log;       // what the preview asked for

		// Translations: the table of the file being edited
		std::string m_TableFolder;
		std::vector<std::string> m_TableFiles;
		int m_TableFile = 0;
		std::vector<std::vector<std::string>> m_Table;
		bool m_TableDirty = false;
		char m_Filter[64] = {}, m_NewName[64] = {}, m_NewText[64] = {}, m_VariableName[64] = {};
	};

}
