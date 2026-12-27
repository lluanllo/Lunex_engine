#pragma once

/**
 * @file WorldPage.h
 * @brief Settings page "World", like Blender's World properties: the Surface of the World
 * Output (a Background with a color, an HDRI or the sky of the day and the night, its strength...),
 * its Clouds and its Volume (fog of the whole world) edited without opening the nodes, and the sun light link. Everything it changes is the World graph (Scene/World).
 */

#include "Panels/Settings/SettingsPage.h"

namespace Lunex {

	namespace Graph { class NodeGraph; struct Node; }

	class WorldPage final : public SettingsPage {
	public:
		const char* GetName() const override { return "World"; }
		const char* GetTooltip() const override { return "World: day and night, clouds, HDRI, fog, sun light"; }
		UI::Icon GetIcon() const override { return UI::Icon::EntityEnvironment; }
		void Draw(const SettingsContext& context) override;

	private:
		void DrawSurface(const SettingsContext& context);
		// False when the graph changed shape (nodes added or removed): stop drawing this frame
		bool DrawBackground(Graph::NodeGraph& graph, Graph::Node& background);
		bool DrawEnvironment(Graph::NodeGraph& graph, Graph::Node& environment);
		void DrawDaySky();
		void DrawClouds();
		void DrawCloudMap();
		void DrawVolume();
		void DrawSunLink();
	};

}
