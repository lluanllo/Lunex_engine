#pragma once

/**
 * @file AnimGraphPanel.h
 * @brief Node editor of animation graphs (.luanimgraph), Unreal's Anim Graph on the canvas every
 * node editor shares: pose nodes, state machines (Tab into them: states and transitions), states
 * (Tab into them: their pose graph), blends, bone controllers and value nodes.
 *
 * The sidebar holds the graph's parameters and, when a character runs the graph (in the editor or
 * in Play), its live state: nodes and links glow by their weight, the current state of each
 * machine and its time, the events of the frame, and parameter values that can be changed live.
 */

#include "Core/Core.h"
#include "Core/UUID.h"
#include "Editor/Scene/OpenDocument.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "UI/Graph/GraphWorkspace.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Lunex {

	class AnimGraphAsset;
	class Model;

	class AnimGraphPanel {
	public:
		AnimGraphPanel();
		~AnimGraphPanel();

		// Opens the graph; `debug` is the character whose live state is shown (any user of the graph if none)
		static void Open(const std::filesystem::path& path, Entity debug = {});
		// A new graph (Output Pose <- state machine) in `folder`
		static std::filesystem::path CreateIn(const std::filesystem::path& folder, const std::string& name = "AnimGraph");

		void OnImGuiRender();
		// Its document, when there is one
		void CollectDocuments(OpenDocuments& out);
		void SetContext(const Ref<Scene>& scene) { m_Scene = scene; }
		static AnimGraphPanel* Get() { return s_Instance; }

	private:
		void OpenFile(const std::filesystem::path& path, Entity debug);
		void Save();
		void DrawToolbar();
		void DrawSidebar();
		void DrawParameters();
		void DrawDebug();

		// Canvas hooks
		bool FilterType(const Graph::NodeGraph& graph, const Graph::NodeTypeInfo& info) const;
		bool NodeBody(Graph::Node& node);
		bool NodeDetails(Graph::Node& node, float width);
		bool CanvasDrop(Graph::NodeGraph& graph, const ImGuiPayload& payload, const glm::vec2& at);
		float NodeActivity(const Graph::Node& node) const;
		float LinkActivity(const Graph::Link& link) const;
		bool NodeBadge(const Graph::Node& node, std::string& text) const;

		// Detail widgets
		bool ClipField(const char* label, std::string& clip, float width);
		bool BoneField(const char* label, std::string& bone, float width);
		bool NotifiesField(Graph::Node& node, float width);
		bool SamplesField(Graph::Node& node, bool twoD, float width, const char* key = "Samples", const char* xLabel = "X", const char* yLabel = "Y");
		bool RandomClipsField(Graph::Node& node, float width);
		bool ParameterField(Graph::Node& node, float width);

		// The character shown and what it plays
		Entity Debugged();
		std::vector<std::string> ClipNames();
		std::vector<std::string> BoneNames();
		Ref<Model> DebugModel();

		Ref<AnimGraphAsset> m_Asset;
		std::filesystem::path m_Path;
		std::unique_ptr<UI::GraphWorkspace> m_Workspace;
		Ref<Scene> m_Scene;
		UUID m_DebugID = 0;
		mutable Entity m_Debug;                     // this frame's Debugged()
		bool m_Open = false;
		bool m_Dirty = false;
		uint64_t m_SeenVersion = 0;
		int m_Focus = 0;
		float m_SidebarRatio = 0.24f;
		char m_BoneFilter[64] = {};

		static inline AnimGraphPanel* s_Instance = nullptr;
	};

}
