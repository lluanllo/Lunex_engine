#pragma once

/**
 * @file UndoHistory.h
 * @brief Undo / redo of everything the editor changes, with a browsable history
 *
 * Nothing has to be registered by hand: when an interaction ends (mouse or key released, no widget
 * being edited) the scene, the render settings and the node graphs being edited are compared with
 * their last known state, and any difference becomes one history entry. Scenes are compared entity
 * by entity and only what differs is restored.
 */

#include "Core/Core.h"
#include "Graph/NodeGraph.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Scene/SceneSnapshot.h"

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace Lunex {

	class Scene;

	class UndoHistory {
	public:
		static UndoHistory& Get();

		// Once per frame in Edit mode. `idle`: no interaction is in progress
		void Update(const Ref<Scene>& scene, bool idle);
		// Something may have changed (input events)
		void MarkActivity() { m_Activity = true; }
		// New / opened scene: the history starts over
		void Reset();

		// Graph being edited right now (call every frame it is shown)
		void TrackGraph(const std::string& name, const std::shared_ptr<Graph::NodeGraph>& graph, std::function<void()> onRestored);

		struct Entry {
			std::string Name;
			std::function<void()> Undo, Redo;
		};
		void Push(Entry entry);

		bool CanUndo() const { return m_Position > 0; }
		bool CanRedo() const { return m_Position < m_Entries.size(); }
		void Undo();
		void Redo();
		// Number of entries applied after the jump
		void JumpTo(size_t position);

		const std::deque<Entry>& GetEntries() const { return m_Entries; }
		size_t GetPosition() const { return m_Position; }

		// History window (click an entry to go to that state)
		void DrawPanel(bool* open);

		// Render settings were restored: lets the owner save them
		std::function<void()> OnSettingsRestored;

	private:
		void CommitScene(const Ref<Scene>& scene, const Ref<SceneSnapshot>& now);
		void CheckSettings();
		void CheckGraphs();

		std::deque<Entry> m_Entries;
		size_t m_Position = 0;
		static constexpr size_t kMaxEntries = 200;

		bool m_Activity = true;
		std::weak_ptr<Scene> m_Scene;
		Ref<SceneSnapshot> m_Last;
		SceneSnapshot::Progress m_Progress;
		bool m_Capturing = false;

		bool m_HasSettings = false;
		PostProcessConfig m_LastSettings;

		struct TrackedGraph {
			std::string Name, Text;
			std::weak_ptr<Graph::NodeGraph> Graph;
			std::function<void()> OnRestored;
			uint64_t Version = 0;
		};
		std::unordered_map<const void*, TrackedGraph> m_Graphs;
	};

}
