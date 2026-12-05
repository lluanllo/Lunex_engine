#include "stpch.h"
#include "UndoHistory.h"

#include "Scene/Scene.h"

#include <imgui.h>

#include <cstring>

namespace Lunex {

	UndoHistory& UndoHistory::Get() { static UndoHistory instance; return instance; }

	void UndoHistory::Reset() {
		m_Entries.clear();
		m_Position = 0;
		m_Last.reset();
		m_Scene.reset();
		m_Capturing = false;
		m_Progress = {};
		m_Activity = true;
		m_Graphs.clear();
	}

	// ============================================================================
	// STACK
	// ============================================================================

	void UndoHistory::Push(Entry entry) {
		m_Entries.resize(m_Position);   // a new change drops what had been undone
		m_Entries.push_back(std::move(entry));
		while (m_Entries.size() > kMaxEntries) m_Entries.pop_front();
		m_Position = m_Entries.size();
	}

	void UndoHistory::Undo() {
		if (!CanUndo()) return;
		m_Capturing = false;
		m_Position--;
		if (m_Entries[m_Position].Undo) m_Entries[m_Position].Undo();
	}

	void UndoHistory::Redo() {
		if (!CanRedo()) return;
		m_Capturing = false;
		if (m_Entries[m_Position].Redo) m_Entries[m_Position].Redo();
		m_Position++;
	}

	void UndoHistory::JumpTo(size_t position) {
		position = std::min(position, m_Entries.size());
		while (m_Position > position) Undo();
		while (m_Position < position) Redo();
	}

	// ============================================================================
	// WATCH
	// ============================================================================

	void UndoHistory::Update(const Ref<Scene>& scene, bool idle) {
		if (!scene) return;
		if (m_Scene.lock() != scene) {
			// Another scene: its current state is the starting point
			m_Entries.clear();
			m_Position = 0;
			m_Scene = scene;
			m_Last.reset();
			m_Capturing = false;
			m_Activity = true;
			m_HasSettings = false;
		}
		if (!idle) { m_Capturing = false; return; }   // mid-drag states are not history
		if (!m_Activity && !m_Capturing) return;

		if (m_Activity) {
			m_Activity = false;
			m_Progress = {};
			m_Capturing = true;
			CheckSettings();
			CheckGraphs();
		}
		// A few milliseconds per frame: big scenes do not hitch
		if (!SceneSnapshot::CaptureStep(*scene, m_Last.get(), m_Progress, 3.0)) return;
		m_Capturing = false;
		CommitScene(scene, m_Progress.Result);
		m_Progress = {};
	}

	void UndoHistory::CommitScene(const Ref<Scene>& scene, const Ref<SceneSnapshot>& now) {
		if (!m_Last) {
			// Starting point of this scene; the project settings are loaded by now
			m_Last = now;
			std::memcpy(&m_LastSettings, &PostProcessRenderer::GetConfig(), sizeof(PostProcessConfig));
			m_HasSettings = true;
			return;
		}
		if (now->SameAs(*m_Last)) return;
		const Ref<SceneSnapshot> before = m_Last, after = now;
		std::weak_ptr<Scene> weak = scene;
		m_Last = now;
		auto apply = [this, weak](const Ref<SceneSnapshot>& to, const Ref<SceneSnapshot>& from) {
			if (Ref<Scene> s = weak.lock()) { to->Apply(*s, *from); m_Last = to; }
		};
		Push({ after->DescribeChange(*before), [apply, before, after] { apply(before, after); }, [apply, before, after] { apply(after, before); } });
	}

	void UndoHistory::CheckSettings() {
		if (!m_HasSettings) return;
		PostProcessConfig& config = PostProcessRenderer::GetConfig();
		if (std::memcmp(&config, &m_LastSettings, sizeof(PostProcessConfig)) == 0) return;
		PostProcessConfig before, after;
		std::memcpy(&before, &m_LastSettings, sizeof(PostProcessConfig));
		std::memcpy(&after, &config, sizeof(PostProcessConfig));
		std::memcpy(&m_LastSettings, &config, sizeof(PostProcessConfig));
		auto apply = [this](const PostProcessConfig& c) {
			std::memcpy(&PostProcessRenderer::GetConfig(), &c, sizeof(PostProcessConfig));
			std::memcpy(&m_LastSettings, &c, sizeof(PostProcessConfig));
			if (OnSettingsRestored) OnSettingsRestored();
		};
		Push({ "Render settings", [apply, before] { apply(before); }, [apply, after] { apply(after); } });
	}

	void UndoHistory::TrackGraph(const std::string& name, const std::shared_ptr<Graph::NodeGraph>& graph, std::function<void()> onRestored) {
		if (!graph) return;
		TrackedGraph& t = m_Graphs[graph.get()];
		if (t.Graph.lock() != graph) {
			t = {};
			t.Graph = graph;
			t.Text = graph->ToText();
			t.Version = graph->GetVersion();
		}
		t.Name = name;
		t.OnRestored = std::move(onRestored);
	}

	void UndoHistory::CheckGraphs() {
		for (auto it = m_Graphs.begin(); it != m_Graphs.end();) {
			TrackedGraph& t = it->second;
			std::shared_ptr<Graph::NodeGraph> graph = t.Graph.lock();
			if (!graph) { it = m_Graphs.erase(it); continue; }
			++it;
			const std::string text = graph->ToText();
			if (text == t.Text) continue;
			const std::string before = t.Text;
			t.Text = text;
			std::weak_ptr<Graph::NodeGraph> weak = graph;
			const void* key = graph.get();
			auto apply = [this, weak, key](const std::string& state) {
				std::shared_ptr<Graph::NodeGraph> g = weak.lock();
				if (!g) return;
				g->FromText(state);
				auto found = m_Graphs.find(key);
				if (found == m_Graphs.end()) return;
				found->second.Text = g->ToText();
				if (found->second.OnRestored) found->second.OnRestored();
			};
			Push({ "Nodes: " + t.Name, [apply, before] { apply(before); }, [apply, text] { apply(text); } });
		}
	}

	// ============================================================================
	// PANEL
	// ============================================================================

	void UndoHistory::DrawPanel(bool* open) {
		if (!*open) return;
		ImGui::SetNextWindowSize(ImVec2(320.0f, 420.0f), ImGuiCond_FirstUseEver);
		if (ImGui::Begin("History", open)) {
			ImGui::BeginDisabled(!CanUndo());
			if (ImGui::Button("Undo")) Undo();
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled(!CanRedo());
			if (ImGui::Button("Redo")) Redo();
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::TextDisabled("%d / %d", static_cast<int>(m_Position), static_cast<int>(m_Entries.size()));
			ImGui::Separator();
			if (ImGui::BeginChild("##entries")) {
				size_t jump = m_Position;
				bool clicked = false;
				if (ImGui::Selectable("Start", m_Position == 0)) { jump = 0; clicked = true; }
				for (size_t i = 0; i < m_Entries.size(); i++) {
					ImGui::PushID(static_cast<int>(i));
					// Undone entries are dimmed
					if (i >= m_Position) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
					if (ImGui::Selectable(m_Entries[i].Name.c_str(), m_Position == i + 1)) { jump = i + 1; clicked = true; }
					if (i >= m_Position) ImGui::PopStyleColor();
					ImGui::PopID();
				}
				if (clicked) JumpTo(jump);
			}
			ImGui::EndChild();
		}
		ImGui::End();
	}

}
