#pragma once

/**
 * @file BehaviorTreePanel.h
 * @brief Node editor of behavior trees (.lubehavior). The tree grows to the right and its children run
 * from top to bottom (each node says its place in the order). The sidebar has the settings of the
 * selected node and the blackboard; in Play, what an entity is doing: the branch that runs glows,
 * nodes tell how they ended, and the values of the blackboard can be seen.
 */

#include "AI/BehaviorTree.h"
#include "Core/Core.h"
#include "Core/UUID.h"
#include "Editor/Scene/OpenDocument.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "UI/Graph/GraphWorkspace.h"

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

namespace Lunex {

	namespace AI { class BehaviorRun; struct Memory; }

	class BehaviorTreePanel {
	public:
		BehaviorTreePanel();
		~BehaviorTreePanel();

		// `watched`: the entity whose state is shown (any that runs it if none)
		static void Open(const std::filesystem::path& path, Entity watched = {});
		static std::filesystem::path CreateIn(const std::filesystem::path& folder, const std::string& name = "Behavior");
		// How a file is written in a component: relative to the assets when it is there
		static std::string Stored(const std::filesystem::path& path);

		void OnImGuiRender();
		// Its document, when there is one
		void CollectDocuments(OpenDocuments& out);
		void SetContext(const Ref<Scene>& scene) { m_Scene = scene; }

	private:
		void OpenFile(const std::filesystem::path& path, Entity watched);
		void Save();
		void Number(const Graph::Node& node);
		void DrawToolbar();
		void DrawBlackboard();
		bool DrawBody(const Graph::Node& node) const;
		const AI::Memory* Live(const Graph::Node& node) const;
		float Glow(const Graph::Node& node) const;
		bool Badge(const Graph::Node& node, std::string& text) const;

		Ref<AI::BehaviorTree> m_Tree;
		std::unique_ptr<UI::GraphWorkspace> m_Workspace;
		Ref<Scene> m_Scene;
		AI::BehaviorRun* m_Run = nullptr;                 // what is shown, this frame
		uint64_t m_Watched = 0;                           // UUID of its entity
		std::unordered_map<Graph::ID, int> m_Order;       // place of each node that is under the root
		bool m_Open = false, m_Dirty = false;
		int m_Focus = 0;
		float m_SidebarRatio = 0.26f;

		static inline BehaviorTreePanel* s_Instance = nullptr;
	};

}
