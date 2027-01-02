#pragma once

/**
 * @file SimAsset.h
 * @brief A simulation (.lusim): its node graph on disk, and the ones to start from. A Gas Domain uses it; the inputs of
 * its graph are the parameters each entity can change.
 */

#include "Core/Core.h"
#include "Graph/NodeGraph.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Lunex::Sim {

	inline constexpr const char* kAssetExtension = ".lusim";

	class SimAsset {
	public:
		std::string Name;
		std::filesystem::path Path;
		std::shared_ptr<Graph::NodeGraph> Graph;

		bool Save();
		std::string FileText() const;   // what Save writes
		static Ref<SimAsset> Load(const std::filesystem::path& path);
		// Shared by path: the editor and every entity see the same graph; reloaded when the file
		// changes on disk and nobody edited it here
		static Ref<SimAsset> GetOrLoad(const std::filesystem::path& path);
		// The changes made here are thrown away: the next GetOrLoad reads the file
		void Forget() { m_LoadedTime = {}; if (Graph) m_SavedVersion = Graph->GetVersion(); }
		// `preset`: one of Presets(), empty for the one every new file starts with. Saved
		static Ref<SimAsset> CreateNew(const std::filesystem::path& path, const std::string& preset = {});

	private:
		std::filesystem::file_time_type m_LoadedTime{};
		uint64_t m_SavedVersion = 0;
	};


	struct Preset {
		const char* Name;
		const char* Group;     // "Fire", "Explosions", "Smoke", "Magic"
		const char* Help;
		void (*Build)(Graph::NodeGraph&);
	};
	const std::vector<Preset>& Presets();
	// The graph of a preset in `graph`, that is emptied first. False: there is none with that name
	bool BuildPreset(Graph::NodeGraph& graph, const std::string& preset);

}
