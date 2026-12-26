#pragma once

/**
 * @file SceneCostPanel.h
 * @brief The models, textures and lights of the scene from the most to the least expensive.
 * A click selects the entities that use one.
 */

#include "Editor/SceneCost/SceneCost.h"

#include <functional>
#include <string>
#include <vector>

namespace Lunex {

	class SceneCostPanel {
	public:
		void OnImGuiRender();
		void SetContext(const Ref<Scene>& scene);
		void Toggle() { m_Open = !m_Open; m_Stale = true; }
		bool IsOpen() const { return m_Open; }

		std::function<void(const std::vector<Entity>&)> OnSelect;

	private:
		void DrawModels();
		void DrawImages();
		void DrawLights();
		void Select(std::vector<Entity> entities);

		Ref<Scene> m_Scene;
		SceneCost m_Cost;
		double m_CountedAt = 0.0;
		bool m_Stale = true;
		bool m_Open = false;
	};

}
