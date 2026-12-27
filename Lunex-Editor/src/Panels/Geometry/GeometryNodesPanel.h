#pragma once

/**
 * @file GeometryNodesPanel.h
 * @brief Node editor of geometry nodes (.lugeo), opened from the Geometry Nodes component or by
 * double-clicking the file. The same editor as the shading graphs (GraphWorkspace) with the
 * geometry fields; it edits the graph the entities use, so the viewport follows every change.
 */

#include "Core/Core.h"
#include "Editor/Scene/OpenDocument.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "UI/Graph/GeometryGraphEditor.h"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace Lunex {

	namespace GeometryNodes { class GeometryNodesAsset; }

	class GeometryNodesPanel {
	public:
		GeometryNodesPanel();
		~GeometryNodesPanel();

		void Open(const std::filesystem::path& path);
		void OnImGuiRender();
		// Its document, when there is one
		void CollectDocuments(OpenDocuments& out);
		void SetContext(const Ref<Scene>& scene) { m_Scene = scene; }

		// Global access for the inspector and the Content Browser
		static GeometryNodesPanel* Get() { return s_Instance; }
		// A new graph (Group Input -> Group Output) in the project's GeometryNodes folder
		static std::filesystem::path CreateForEntity(const std::string& entityName, const std::function<void(Graph::NodeGraph&)>& build = {});
		// "205 particles of 3 emitters"
		static std::string ParticleSummary(const GeometryNodesState& state);

	private:
		void Save();
		void DrawToolbar();
		void DrawStatus();
		// The entity whose last evaluation is shown (errors, size): the first one using this graph
		Entity FindViewed();

		Ref<GeometryNodes::GeometryNodesAsset> m_Asset;
		std::unique_ptr<UI::GeometryGraphEditor> m_Graph;
		Ref<Scene> m_Scene;
		Entity m_Viewed;                             // this frame's FindViewed()
		std::map<Graph::ID, std::string> m_Errors;   // of the viewed entity, by node
		bool m_Open = false;
		bool m_Dirty = false;
		uint64_t m_SeenVersion = 0;   // graph version when the panel last looked (dirty tracking)
		int m_Focus = 0;
		float m_SidebarRatio = 0.22f;

		static inline GeometryNodesPanel* s_Instance = nullptr;
	};

}
