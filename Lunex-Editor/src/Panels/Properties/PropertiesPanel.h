#pragma once

/**
 * @file PropertiesPanel.h
 * @brief Properties of the selected entity: name, Add menu, category filter and one card
 * per component. The cards are drawn by the inspectors of ComponentInspectorRegistry.
 */

#include "Inspectors.h"
#include "UI/Components/ComponentDrawer.h"
#include "Core/Core.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"

#include <functional>

namespace Lunex {

	class MaterialAsset;
	struct ComponentInspector;

	class PropertiesPanel {
	public:
		PropertiesPanel() = default;
		PropertiesPanel(const Ref<Scene>& context);

		void SetContext(const Ref<Scene>& context);
		void SetSelectedEntity(Entity entity);

		void OnImGuiRender();

		// "Nodes" button of a material card: open the material editor
		void SetOnMaterialEditCallback(const std::function<void(Ref<MaterialAsset>)>& callback) { m_Inspector.OnMaterialEdit = callback; }

	private:
		void DrawComponents(Entity entity);
		void DrawHeader(Entity entity);
		void DrawAddMenu(Entity entity);
		void DrawAddEntry(Entity entity, const ComponentInspector& inspector);
		void DrawEmptyState();

		Ref<Scene> m_Context;
		Entity m_SelectedEntity;
		InspectorContext m_Inspector;
		char m_AddSearch[64] = {};
		UI::ComponentCategory m_AddCategory = UI::ComponentCategory::All;   // last group drawn in the Add popup
	};

}
