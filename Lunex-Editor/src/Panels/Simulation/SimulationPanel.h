#pragma once

/**
 * @file SimulationPanel.h
 * @brief Node editor of simulations (.lusim): the gas in a view of its own with a timeline under it, and its graph at
 * the side. It edits the graph the entities use, so the scene follows every change.
 *
 * SimulationPanel.cpp: the document, the toolbar, the library. SimulationView.cpp: the view and what is drawn over
 * it. SimulationTimeline.cpp: time.
 */

#include "SimulationStage.h"
#include "Core/Core.h"
#include "Editor/Scene/OpenDocument.h"
#include "Scene/Entity.h"
#include "UI/Graph/GraphWorkspace.h"

#include <imgui.h>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Lunex {

	namespace Sim { class SimAsset; }

	class SimulationPanel {
	public:
		SimulationPanel();
		~SimulationPanel();

		static void Open(const std::filesystem::path& path);
		// Without a preset (Sim::Presets) the library is shown when it is opened
		static std::filesystem::path CreateIn(const std::filesystem::path& folder, const std::string& name = "Simulation", const std::string& preset = {});
		// A graph with the settings and the sources of a domain, that takes it from then on
		static std::filesystem::path CreateFromDomain(Entity domain);
		static std::filesystem::path ProjectFolder();

		// Puts it in the scene
		std::function<void(const std::filesystem::path&)> OnPlace;

		// Simulates and draws: outside of ImGui
		void OnUpdate(float seconds);
		void OnImGuiRender();
		void CollectDocuments(OpenDocuments& out);

	private:
		void OpenFile(const std::filesystem::path& path);
		void Save();
		Graph::NodeGraph& Shown();   // the graph in the canvas

		void DrawToolbar();
		void DrawLibrary();
		void LoadPreset(const char* name);
		void PaintCards(float seconds);
		void AddNode(const char* type);
		void DrawErrors();

		void DrawView(const ImVec2& size);
		void DrawViewBar(const ImVec2& origin, const ImVec2& size);
		void DrawOverlays(const ViewportProjection& projection, ImDrawList* dl);
		bool DrawHandle(const ViewportProjection& projection, ImDrawList* dl, glm::vec3& position);   // true: the mouse is on it
		void DrawTimeline();

		Ref<Sim::SimAsset> m_Asset;
		std::unique_ptr<UI::GraphWorkspace> m_Workspace;
		std::unique_ptr<SimulationStage> m_Stage;

		bool m_Open = false, m_Dirty = false, m_Visible = false;
		bool m_ShowLibrary = false, m_AskPreset = false;
		bool m_ShowBox = true, m_ShowShapes = true;
		int m_Focus = 0;
		uint64_t m_SeenVersion = 0;
		float m_Split = 0.4f, m_SidebarRatio = 0.38f;
		ImVec2 m_ViewSize{ 0, 0 };

		int m_Axis = -1;                 // of the handle being dragged
		Graph::ID m_Bar = 0;             // node whose timeline bar is dragged
		bool m_BarEnd = false;
		float m_BarSeconds = 0.0f;       // length of the timeline while a bar is dragged

		struct Card { Ref<Texture2D> Picture; };
		std::map<std::string, Card> m_Cards;
		std::unique_ptr<SimulationStage> m_Painter;
		std::string m_Painting;

		static inline SimulationPanel* s_Instance = nullptr;
	};

}
