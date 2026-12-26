#pragma once

/**
 * @file SceneHierarchyPanel.h
 * @brief Outliner: the entities of the scene as a tree
 *
 * Shows and edits the shared EntitySelection; every operation on entities (duplicate, delete,
 * group, parent, prefabs) is delegated to EntityOperations, the same the viewport uses.
 */

#include "Core/Core.h"
#include "Log/Log.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "../UI/UICore.h"
#include "../UI/UILayout.h"

#include <vector>

namespace Lunex {

	class EntitySelection;
	class EntityOperations;

	// ============================================================================
	// HIERARCHY PANEL STYLE
	// ============================================================================

	struct HierarchyPanelStyle {
		// Colors (neutral gray theme, warm accent)
		UI::Color WindowBg = UI::Color::FromHex(0x1C1C1C);
		UI::Color ChildBg = UI::Color::FromHex(0x1C1C1C);
		UI::Color ItemEven = UI::Color(0.108f, 0.108f, 0.108f, 1.0f);
		UI::Color ItemOdd = UI::Color(0.122f, 0.122f, 0.122f, 1.0f);
		UI::Color ItemHover = UI::Color(0.184f, 0.184f, 0.184f, 1.0f);
		UI::Color ItemSelected = UI::Color(0.851f, 0.510f, 0.169f, 0.22f);
		UI::Color ItemSelectedBorder = UI::Color(0.851f, 0.510f, 0.169f, 0.90f);
		// Active element (last selected) - Light orange (Blender-style)
		UI::Color ItemActive = UI::Color(0.90f, 0.60f, 0.20f, 0.40f);
		UI::Color ItemActiveBorder = UI::Color(1.0f, 0.70f, 0.25f, 0.90f);
		// Non-active selected elements - Dark orange (Blender-style)
		UI::Color ItemSelectedMulti = UI::Color(0.70f, 0.40f, 0.10f, 0.30f);
		UI::Color ItemSelectedMultiBorder = UI::Color(0.80f, 0.50f, 0.15f, 0.70f);
		UI::Color TextPrimary = UI::Colors::TextPrimary();
		UI::Color TextMuted = UI::Colors::TextSecondary();
		UI::Color Border = UI::Color(0.084f, 0.084f, 0.084f, 1.0f);
		UI::Color SeparatorLine = UI::Color(0.207f, 0.207f, 0.207f, 1.0f);

		// Entity type indicator colors
		UI::Color TypeCamera = UI::Color(0.40f, 0.75f, 0.95f, 1.0f);    // Light Blue
		UI::Color TypeLight = UI::Color(0.95f, 0.85f, 0.30f, 1.0f);     // Yellow
		UI::Color TypeMesh = UI::Color(0.30f, 0.85f, 0.40f, 1.0f);      // Green
		UI::Color TypeSprite = UI::Color(0.80f, 0.50f, 0.80f, 1.0f);    // Purple
		UI::Color TypeDefault = UI::Color(0.65f, 0.65f, 0.68f, 1.0f);   // Gray

		// Sizing
		float IndentSpacing = 16.0f;
		float ItemHeight = 24.0f;
		float IconSize = 16.0f;
		float TypeIndicatorWidth = 3.0f;
	};

	class SceneHierarchyPanel {
	public:
		SceneHierarchyPanel(EntitySelection& selection, EntityOperations& operations)
			: m_Selection(selection), m_Operations(operations) {}

		void SetContext(const Ref<Scene>& scene);
		void OnImGuiRender();

		// Starts renaming the active entity in place (F2)
		void RenameSelectedEntity();

		HierarchyPanelStyle& GetStyle() { return m_Style; }

	private:
		void RenderToolbar();
		void RenderSearchBar();
		void RenderEntityList();
		void RenderContextMenu();
		void DrawEntityNode(Entity entity, int depth);
		void DrawSubmeshes(Entity entity, int depth);
		// The eye at the right end of a row: state, click, drag over others, Alt+click
		void DrawEye(Entity entity, const ImVec2& rowMin, const ImVec2& rowMax, bool rowHovered);
		void RenderEntityContextMenu(Entity entity);
		void HandleClick(Entity entity);
		void HandleDragDrop(Entity entity);
		void HandleShortcuts();

		void SelectRange(Entity from, Entity to);
		void BeginRename(Entity entity);
		bool IsSearching() const { return m_SearchFilter[0] != '\0'; }
		std::vector<Entity> FindMatches() const;
		UI::Color GetEntityTypeColor(Entity entity) const;
		std::vector<Entity> GetRootEntities() const;

	private:
		EntitySelection& m_Selection;
		EntityOperations& m_Operations;
		Ref<Scene> m_Context;
		HierarchyPanelStyle m_Style;

		// Order in which entities were drawn last frame (for Shift+click range selection)
		std::vector<Entity> m_DrawOrder;
		std::vector<Entity> m_DrawOrderBuilding;

		// Selected somewhere else (viewport, search, a script): its parents open and its row comes into view
		Entity m_LastActive, m_Reveal;
		std::vector<Entity> m_RevealPath;

		// Held down after clicking an eye: the eyes passed over take the same state
		enum class EyeStroke { None, Hide, Show };
		EyeStroke m_EyeStroke = EyeStroke::None;

		int m_RowIndex = 0;
		int m_TotalEntities = 0;
		char m_SearchFilter[256] = "";

		bool m_IsRenaming = false;
		Entity m_EntityBeingRenamed;
		char m_RenameBuffer[256] = "";
	};

}
