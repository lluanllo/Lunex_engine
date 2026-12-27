#pragma once

/**
 * @file SoundGraphPanel.h
 * @brief Node editor of sound graphs (the graph of a .luaudio). It is heard from here: what sounds glows, numbers are
 * heard as they are dragged, and the sidebar has what the game would say (the distance, the parameters and the
 * switches the graph uses). The rest of the asset (bus, volume, limits) stays in the Audio Editor.
 */

#include "Audio/AudioEngine.h"
#include "Editor/Scene/OpenDocument.h"
#include "Panels/ContentBrowser/AudioWaveformLoader.h"
#include "UI/Graph/GraphWorkspace.h"

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace Lunex {

	class SoundGraphPanel {
	public:
		SoundGraphPanel();
		~SoundGraphPanel();

		static void Open(const std::filesystem::path& path);
		// A new asset with a graph: one Random with three places for clips
		static std::filesystem::path CreateIn(const std::filesystem::path& folder);

		void OnImGuiRender();
		// Its document, when there is one
		void CollectDocuments(OpenDocuments& out);

	private:
		void OpenFile(const std::filesystem::path& path);
		void Save();
		void TogglePlay();
		void DrawToolbar();
		void DrawListening();
		bool DrawBody(Graph::Node& node);
		bool DrawClip(Graph::Node& node);
		bool Badge(const Graph::Node& node, std::string& text) const;
		bool Drop(Graph::NodeGraph& graph, const ImGuiPayload& payload, const glm::vec2& at);

		Ref<AudioAsset> m_Asset;
		std::unique_ptr<UI::GraphWorkspace> m_Workspace;
		AudioWaveformLoader m_Waves;
		AudioVoice m_Voice = 0;
		// Of the graph as it is now, once per frame
		std::unordered_set<Graph::ID> m_Active, m_Used;
		std::unordered_map<Graph::ID, std::string> m_Problems;
		std::unordered_map<std::string, float> m_Progress;   // of each file that sounds, 0..1
		float m_Distance = 0.0f;
		bool m_Open = false, m_Dirty = false, m_Again = false;
		int m_Focus = 0;
		float m_SidebarRatio = 0.24f;

		static inline SoundGraphPanel* s_Instance = nullptr;
	};

}
